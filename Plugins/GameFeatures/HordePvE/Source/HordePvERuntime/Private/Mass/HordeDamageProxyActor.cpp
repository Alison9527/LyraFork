// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/HordeDamageProxyActor.h"

#include "AbilitySystem/Attributes/LyraHealthSet.h"
#include "AbilitySystem/LyraAbilitySystemComponent.h"
#include "Character/LyraHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameplayEffect.h"
#include "GameplayEffectExecutionCalculation.h"
#include "LyraGameplayTags.h"
#include "Mass/MassReplicationManager.h"
#include "Net/UnrealNetwork.h"
#include "Physics/LyraCollisionChannels.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "System/LyraAssetManager.h"
#include "System/LyraGameData.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeDamageProxyActor)

DEFINE_LOG_CATEGORY_STATIC(LogHordeDamage, Log, All);

namespace
{
	// 与 AHordeProxyActor 保持一致的占位资源：Manny + 它的物理资产。
	// 正式怪物模型请在蓝图子类里替换 HitMeshAsset / HitPhysicsAsset。
	static const TCHAR* DefaultHitMeshPath = TEXT("SkeletalMesh'/Game/Characters/Heroes/Mannequin/Meshes/SKM_Manny.SKM_Manny'");
	static const TCHAR* DefaultHitPhysicsPath = TEXT("PhysicsAsset'/Game/Characters/Heroes/Mannequin/Rig/PA_Mannequin.PA_Mannequin'");
}

AHordeDamageProxyActor::AHordeDamageProxyActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	// 位置由 FastArray 视觉插值（客户端）/ Mass Processor（服务端）驱动，
	// 不复制 Movement，避免两套位置来源打架。
	SetReplicateMovement(false);

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("DamageProxyRoot"));
	SetRootComponent(Root);

	HitCapsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("HitCapsule"));
	HitCapsule->SetupAttachment(Root);
	HitCapsule->InitCapsuleSize(HitCapsuleRadius, HitCapsuleHalfHeight);
	// Entity 的 Transform 落在 NavMesh 表面（脚底），胶囊中心需要抬半个身高。
	HitCapsule->SetRelativeLocation(FVector(0.0f, 0.0f, HitCapsuleHalfHeight));
	// 与 LyraCharacter 使用完全相同的官方碰撞 profile。之前手工
	// SetCollisionResponseToAllChannels(Ignore) 的写法在 profile 里注册的
	// ObjectType / bCanModify 上容易与武器射线不一致，导致「看到命中特效但没有伤害」。
	HitCapsule->SetCollisionProfileName(TEXT("LyraPawnCapsule"));

	HitMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("HitMesh"));
	HitMesh->SetupAttachment(Root);
	HitMesh->SetHiddenInGame(true);
	HitMesh->SetVisibility(false);
	HitMesh->SetCollisionProfileName(TEXT("LyraPawnMesh"));

	// LyraPawnCapsule 默认只 Block Weapon_Capsule；武器 DetermineTraceChannel
	// 返回的是 Weapon 通道，所以两个组件都显式 Block 两个武器通道做双保险。
	// 这样 bTraceComplex=true 命中 SkeletalMesh(PhysicsAsset) 或回退到胶囊都能接住。
	for (UPrimitiveComponent* HitComponent : { static_cast<UPrimitiveComponent*>(HitCapsule.Get()), static_cast<UPrimitiveComponent*>(HitMesh.Get()) })
	{
		HitComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		HitComponent->SetCollisionResponseToChannel(Lyra_TraceChannel_Weapon, ECR_Block);
		HitComponent->SetCollisionResponseToChannel(Lyra_TraceChannel_Weapon_Capsule, ECR_Block);
	}

	AbilitySystemComponent = CreateDefaultSubobject<ULyraAbilitySystemComponent>(TEXT("HordeASC"));
	HealthSet = CreateDefaultSubobject<ULyraHealthSet>(TEXT("HordeHealthSet"));
	HealthComponent = CreateDefaultSubobject<ULyraHealthComponent>(TEXT("HordeHealthComponent"));

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshFinder(DefaultHitMeshPath);
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> PhysicsFinder(DefaultHitPhysicsPath);
	if (MeshFinder.Succeeded())
	{
		HitMeshAsset = MeshFinder.Object;
	}
	if (PhysicsFinder.Succeeded())
	{
		HitPhysicsAsset = PhysicsFinder.Object;
	}
}

void AHordeDamageProxyActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AHordeDamageProxyActor, HordeNetID);
	DOREPLIFETIME(AHordeDamageProxyActor, InitialMaxHealth);
}

UAbilitySystemComponent* AHordeDamageProxyActor::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent.Get();
}

void AHordeDamageProxyActor::PostInitializeComponents()
{
	// PostActorConstruction 的顺序是：
	//   InitializeComponents() -> PostInitializeComponents() -> BeginPlay()
	// UAbilitySystemComponent::InitializeComponent() 会扫描 Owner 上的所有
	// UAttributeSet DSO 并加入 SpawnedAttributes（Lyra 官方依赖的就是这个机制，
	// 见 ALyraCharacterWithAbilities 的构造函数注释）。
	// 因此这里才是可以安全写 GAS 属性的最早时机；SpawnActorDeferred 阶段不行。
	Super::PostInitializeComponents();

	InitializeAbilitySystem();
}

void AHordeDamageProxyActor::InitializeAbilitySystem()
{
	if (bAbilitySystemInitialized || !AbilitySystemComponent || !HealthSet)
	{
		return;
	}

	// 兜底：万一 InitializeComponent 没能把 HealthSet 登记进来（例如子类改了
	// Outer 或非 DSO 创建），这里补一次；AddSpawnedAttribute 内部会去重。
	// 用 .Get() 传裸指针，TObjectPtr 无法让模板推导出 T*。
	if (!AbilitySystemComponent->HasAttributeSetForAttribute(ULyraHealthSet::GetHealthAttribute()))
	{
		AbilitySystemComponent->AddAttributeSetSubobject(HealthSet.Get());
	}

	if (!AbilitySystemComponent->HasAttributeSetForAttribute(ULyraHealthSet::GetHealthAttribute()))
	{
		// 仍然拿不到就只报警、不写属性：SetNumericAttributeBase 内部
		// ensureMsgf(GetAttributeSubobject(...))，缺 Set 时必定弹断言。
		UE_LOG(LogHordeDamage, Error,
			TEXT("[Init] ULyraHealthSet not registered on ASC (NetID=%d); damage will not work"),
			HordeNetID);
		return;
	}

	AbilitySystemComponent->InitAbilityActorInfo(this, this);

	const bool bAuthority = HasAuthority();
	if (bAuthority && HealthComponent)
	{
		// 先绑定、再初始化：InitializeWithAbilitySystem 末尾会立刻广播一次
		// OnHealthChanged（旧值 == 新值），绑定在前才能把它当作「GAS 链路已就绪」的确诊信号。
		HealthComponent->OnHealthChanged.AddDynamic(this, &ThisClass::HandleHealthChanged);
	}

	bAbilitySystemInitialized = true;

	if (bAuthority)
	{
		// 先写 MaxHealth，HealthComponent::InitializeWithAbilitySystem 会用
		// HealthSet->GetMaxHealth() 再重置一次 Health，顺序不能反。
		ApplyHealthAttributes(InitialMaxHealth);

		if (HealthComponent)
		{
			HealthComponent->InitializeWithAbilitySystem(AbilitySystemComponent.Get());
		}
	}
}

void AHordeDamageProxyActor::ApplyHealthAttributes(float InMaxHealth)
{
	if (!AbilitySystemComponent)
	{
		return;
	}

	// SetNumericAttributeBase -> FActiveGameplayEffectsContainer::SetAttributeBaseValue
	// 内部是 ensureMsgf(Owner->GetAttributeSubobject(Attribute.GetAttributeSetClass()))。
	// SpawnedAttributes 里没有 ULyraHealthSet 时，会弹出
	// "Unable to get attribute set for attribute MaxHealth" 断言。
	// 显式校验后再写：任何时序问题都只退化成一条日志，不会中断游戏。
	if (!AbilitySystemComponent->HasAttributeSetForAttribute(ULyraHealthSet::GetMaxHealthAttribute()) ||
		!AbilitySystemComponent->HasAttributeSetForAttribute(ULyraHealthSet::GetHealthAttribute()))
	{
		UE_LOG(LogHordeDamage, Verbose,
			TEXT("[Health] skip write: HealthSet not in SpawnedAttributes (NetID=%d, MaxHealth=%.1f)"),
			HordeNetID, InMaxHealth);
		return;
	}

	AbilitySystemComponent->SetNumericAttributeBase(ULyraHealthSet::GetMaxHealthAttribute(), InMaxHealth);
	AbilitySystemComponent->SetNumericAttributeBase(ULyraHealthSet::GetHealthAttribute(), InMaxHealth);
}

void AHordeDamageProxyActor::BeginPlay()
{
	Super::BeginPlay();

	// 兜底：正常路径已在 PostInitializeComponents 完成，这里防止流关卡 /
	// 子类覆盖等路径漏掉初始化。
	InitializeAbilitySystem();

	if (HitMesh)
	{
		HitMesh->SetHiddenInGame(true);
		HitMesh->SetVisibility(false);
		if (HitMeshAsset)
		{
			HitMesh->SetSkeletalMesh(HitMeshAsset);
		}
		if (HitPhysicsAsset)
		{
			HitMesh->SetPhysicsAsset(HitPhysicsAsset);
		}
	}

	// 无论哪一端都打印一次：如果连这行都没有，说明 DLL 没更新 / 代理根本没生成。
	UE_LOG(LogHordeDamage, Warning, TEXT("[Init] %s"), *GetDebugStateString());

	RegisterWithManager();
}

void AHordeDamageProxyActor::SetHordeNetID(int32 InNetID)
{
	HordeNetID = InNetID;
	ForceNetUpdate();
	RegisterWithManager();
}

void AHordeDamageProxyActor::SetInitialMaxHealth(float InMaxHealth)
{
	InitialMaxHealth = FMath::Max(1.0f, InMaxHealth);

	// SpawnActorDeferred -> FinishSpawningActor 之间，Actor 的
	// InitializeComponents() 还没执行，ASC 的 SpawnedAttributes 里没有
	// ULyraHealthSet。这时调用 SetNumericAttributeBase 会命中
	// FActiveGameplayEffectsContainer::SetAttributeBaseValue 的
	// ensureMsgf("Unable to get attribute set for attribute %s") 断言
	// （堆栈：SpawnDamageProxy -> SetNumericAttributeBase -> GameplayEffect.cpp:3994）。
	// 所以 deferred 阶段只记录数值，属性写入统一交给
	// PostInitializeComponents()/InitializeAbilitySystem() 完成。
	// 若调用发生在初始化之后（运行中修改血量上限），才同步刷新 ASC。
	if (bAbilitySystemInitialized && HasAuthority())
	{
		ApplyHealthAttributes(InitialMaxHealth);
	}

	ForceNetUpdate();
}

void AHordeDamageProxyActor::OnRep_HordeNetID()
{
	RegisterWithManager();
}

void AHordeDamageProxyActor::RegisterWithManager()
{
	if (bRegisteredWithManager || HordeNetID == 0)
	{
		return;
	}

	if (AMassReplicationManager* Manager = AMassReplicationManager::Get(GetWorld()))
	{
		Manager->RegisterDamageProxy(HordeNetID, this);
		bRegisteredWithManager = true;
	}
}

void AHordeDamageProxyActor::ApplyClientVisualTransform(const FVector& Location, float Yaw)
{
	// Dedicated Server 不跑客户端插值，位置由 Mass Processor 设置；
	// Listen Server / 客户端由 FastArray 视觉插值驱动，保证碰撞体与模型重合。
	SetActorLocationAndRotation(Location, FRotator(0.0f, Yaw, 0.0f));
}

void AHordeDamageProxyActor::HandleHealthChanged(ULyraHealthComponent* InHealthComponent, float OldValue, float NewValue, AActor* DamageInstigator)
{
	const float MaxHealth = InHealthComponent ? InHealthComponent->GetMaxHealth() : InitialMaxHealth;

	// 日志先打、判断在后：初始化时那次「80 -> 80」广播也要可见，
	// 用来确认 ASC / HealthSet / HealthComponent 委托这条链路是通的。
	// 用 Warning 级别，避免被 Output Log 的 Log 级别过滤掉。
	UE_LOG(LogHordeDamage, Warning,
		TEXT("NetID=%d Health %.1f -> %.1f / %.1f (Instigator=%s, Authority=%d, Role=%d)"),
		HordeNetID, OldValue, NewValue, MaxHealth, *GetNameSafe(DamageInstigator),
		HasAuthority() ? 1 : 0, static_cast<int32>(GetLocalRole()));

	// HealthSet 在客户端也会 OnRep 广播，只有服务端有权回写 Mass Fragment。
	if (!HasAuthority() || HordeNetID == 0)
	{
		return;
	}

	if (AMassReplicationManager* Manager = AMassReplicationManager::Get(GetWorld()))
	{
		Manager->ReportDamage(HordeNetID, NewValue, MaxHealth);
	}
}

void AHordeDamageProxyActor::ApplyTestDamage(float Amount)
{
	if (!HasAuthority() || !AbilitySystemComponent)
	{
		UE_LOG(LogHordeDamage, Warning, TEXT("[Test] skipped: Authority=%d ASC=%s"),
			HasAuthority() ? 1 : 0, *GetNameSafe(AbilitySystemComponent.Get()));
		return;
	}

	const TSubclassOf<UGameplayEffect> DamageGE =
		ULyraAssetManager::GetSubclass(ULyraGameData::Get().DamageGameplayEffect_SetByCaller);
	if (!DamageGE)
	{
		UE_LOG(LogHordeDamage, Error,
			TEXT("[Test] DamageGameplayEffect_SetByCaller not found; check ULyraGameData asset"));
		return;
	}

	const UGameplayEffect* GEOwner = DamageGE->GetDefaultObject<UGameplayEffect>();
	const float OldHealth = HealthComponent ? HealthComponent->GetHealth() : -1.0f;

	// 先打印 GE 配置，避免「Handle 有效但伤害为 0」时盲猜。
	// 若 Executions 里有 LyraDamageExecution，伤害会从 Source 的
	// ULyraCombatSet.BaseDamage 计算；DamageProxy 没有 CombatSet，BaseDamage=0，
	// 于是 SetByCaller.Damage 被忽略，表现为「GE 施加成功但血量不变」。
	UE_LOG(LogHordeDamage, Warning,
		TEXT("[Test] GE=%s Modifiers=%d Executions=%d OldHealth=%.1f"),
		*GetPathNameSafe(DamageGE.Get()),
		GEOwner ? GEOwner->Modifiers.Num() : 0,
		GEOwner ? GEOwner->Executions.Num() : 0,
		OldHealth);

	if (GEOwner)
	{
		for (int32 ModIndex = 0; ModIndex < GEOwner->Modifiers.Num(); ++ModIndex)
		{
			const FGameplayModifierInfo& Modifier = GEOwner->Modifiers[ModIndex];
			FName SetByCallerName;
			const bool bHasSetByCallerName = Modifier.ModifierMagnitude.GetSetByCallerDataNameIfPossible(SetByCallerName);
			UE_LOG(LogHordeDamage, Warning,
				TEXT("[Test]   Mod[%d] Attr=%s Op=%s Calc=%s SetByCaller=%s"),
				ModIndex, *Modifier.Attribute.GetName(),
				*UEnum::GetValueAsString(static_cast<EGameplayModOp::Type>(Modifier.ModifierOp)),
				*UEnum::GetValueAsString(Modifier.ModifierMagnitude.GetMagnitudeCalculationType()),
				bHasSetByCallerName ? *SetByCallerName.ToString() : TEXT("<none>"));
		}

		for (int32 ExecIndex = 0; ExecIndex < GEOwner->Executions.Num(); ++ExecIndex)
		{
			UE_LOG(LogHordeDamage, Warning, TEXT("[Test]   Exec[%d]=%s"),
				ExecIndex, *GetNameSafe(GEOwner->Executions[ExecIndex].CalculationClass));
		}
	}

	FGameplayEffectSpecHandle Spec = AbilitySystemComponent->MakeOutgoingSpec(
		DamageGE, 1.0f, AbilitySystemComponent->MakeEffectContext());
	if (!Spec.IsValid() || !Spec.Data.IsValid())
	{
		UE_LOG(LogHordeDamage, Error, TEXT("[Test] MakeOutgoingSpec failed for %s"), *GetNameSafe(DamageGE.Get()));
		return;
	}

	Spec.Data->SetSetByCallerMagnitude(LyraGameplayTags::SetByCaller_Damage, Amount);
	const FActiveGameplayEffectHandle AppliedHandle =
		AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());

	const float NewHealth = HealthComponent ? HealthComponent->GetHealth() : -1.0f;
	UE_LOG(LogHordeDamage, Warning,
		TEXT("[Test] applied %.1f via %s (NetID=%d, HandleValid=%d, Health %.1f -> %.1f, Delta=%.1f)"),
		Amount, *GetNameSafe(DamageGE.Get()), HordeNetID, AppliedHandle.IsValid() ? 1 : 0,
		OldHealth, NewHealth, NewHealth - OldHealth);
}

FString AHordeDamageProxyActor::GetDebugStateString() const
{
	const ULyraHealthSet* RegisteredSet = AbilitySystemComponent
		? AbilitySystemComponent->GetSet<ULyraHealthSet>() : nullptr;

	return FString::Printf(
		TEXT("NetID=%d Authority=%d Role=%d NetMode=%d Loc=%s Health=%.1f/%.1f ASC=%s HealthSet=%s ASC.GetSet=%s HC=%s ")
		TEXT("Capsule[Enabled=%d WeaponResp=%d] Mesh[Enabled=%d WeaponResp=%d PhysAsset=%s] Registered=%d"),
		HordeNetID,
		HasAuthority() ? 1 : 0,
		static_cast<int32>(GetLocalRole()),
		GetWorld() ? static_cast<int32>(GetWorld()->GetNetMode()) : -1,
		*GetActorLocation().ToString(),
		HealthComponent ? HealthComponent->GetHealth() : -1.0f,
		HealthComponent ? HealthComponent->GetMaxHealth() : -1.0f,
		*GetNameSafe(AbilitySystemComponent.Get()),
		*GetNameSafe(HealthSet.Get()),
		*GetNameSafe(RegisteredSet),
		*GetNameSafe(HealthComponent.Get()),
		HitCapsule ? static_cast<int32>(HitCapsule->GetCollisionEnabled()) : -1,
		HitCapsule ? static_cast<int32>(HitCapsule->GetCollisionResponseToChannel(Lyra_TraceChannel_Weapon)) : -1,
		HitMesh ? static_cast<int32>(HitMesh->GetCollisionEnabled()) : -1,
		HitMesh ? static_cast<int32>(HitMesh->GetCollisionResponseToChannel(Lyra_TraceChannel_Weapon)) : -1,
		*GetNameSafe(HitMesh ? HitMesh->GetPhysicsAsset() : nullptr),
		bRegisteredWithManager ? 1 : 0);
}

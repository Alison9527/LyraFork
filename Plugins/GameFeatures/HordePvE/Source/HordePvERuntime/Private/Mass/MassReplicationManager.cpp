// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/MassReplicationManager.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/LyraCombatSet.h"
#include "AbilitySystem/Attributes/LyraHealthSet.h"
#include "AbilitySystem/LyraAbilitySystemComponent.h"
#include "AI/HordeAILog.h"
#include "Character/LyraHealthComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "LyraGameplayTags.h"
#include "Mass/HordeDamageProxyActor.h"
#include "Mass/HordeProxyActor.h"
#include "Mass/HordeZombieVisuals.h"
#include "Net/UnrealNetwork.h"
#include "Physics/LyraCollisionChannels.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassReplicationManager)

DEFINE_LOG_CATEGORY_STATIC(LogHordeReplication, Log, All);

namespace
{
	FTransform MakeHiddenTransform()
	{
		return FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);
	}

	// 分层诊断：先绕过武器射线直接验证 GAS 链路，再看代理状态是否可被射线命中。
	static FAutoConsoleCommandWithWorldAndArgs GHordeDamageTestCmd(
		TEXT("horde.Damage.Test"),
		TEXT("Apply Lyra's DamageGameplayEffect_SetByCaller directly to every Horde damage proxy, bypassing weapon traces. Usage: horde.Damage.Test [Amount=25]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const float Amount = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 25.0f;

			// GE 必须在权威端施加。用户在客户端窗口执行时，PIE 的服务端世界
			// 与客户端世界同进程，直接从 WorldContexts 里找权威世界，避免
			// 「在客户端跑了命令却什么都没发生」这种误判。
			AMassReplicationManager* Manager = AMassReplicationManager::Get(World);
			if (!Manager || !Manager->HasAuthority())
			{
				if (GEngine)
				{
					for (const FWorldContext& Context : GEngine->GetWorldContexts())
					{
						UWorld* Candidate = Context.World();
						if (!Candidate || Candidate == World)
						{
							continue;
						}
						if (AMassReplicationManager* CandidateManager = AMassReplicationManager::Get(Candidate))
						{
							if (CandidateManager->HasAuthority())
							{
								Manager = CandidateManager;
								break;
							}
						}
					}
				}
			}

			if (!Manager)
			{
				UE_LOG(LogHordeReplication, Warning, TEXT("horde.Damage.Test: no AMassReplicationManager in any world"));
				return;
			}
			if (!Manager->HasAuthority())
			{
				UE_LOG(LogHordeReplication, Warning,
					TEXT("horde.Damage.Test: no authoritative world in this process. Run it in the SERVER window or on the dedicated server console."));
				return;
			}

			Manager->ApplyTestDamage(Amount);
		}));

	static FAutoConsoleCommandWithWorldAndArgs GHordeDamageDumpCmd(
		TEXT("horde.Damage.Dump"),
		TEXT("Dump NetID / authority / health / collision response of all Horde damage proxies."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (AMassReplicationManager* Manager = AMassReplicationManager::Get(World))
			{
				Manager->DumpDamageProxies();
			}
			else
			{
				UE_LOG(LogHordeReplication, Warning, TEXT("horde.Damage.Dump: no AMassReplicationManager in this world"));
			}
		}));

	// 决定性诊断：用与 Lyra 武器完全相同的通道 / bTraceComplex 从本地玩家视角射一条线，
	// 直接回答「开枪到底打中了谁」。GE 只会施加给 HitResult.GetActor() 的 ASC，
	// 尸群命中管理器时读取 Hit.Item，旧版实体从独立代理读取 NetID。
	static FAutoConsoleCommandWithWorldAndArgs GHordeDamageProbeCmd(
		TEXT("horde.Damage.Probe"),
		TEXT("Run a Lyra-identical weapon trace from the local player's view and dump every hit actor (class / NetID / ASC / blocking)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (!World)
			{
				return;
			}

			APlayerController* PC = World->GetFirstPlayerController();
			if (!PC)
			{
				UE_LOG(LogHordeReplication, Warning, TEXT("[Probe] no local PlayerController"));
				return;
			}

			FVector ViewLoc = FVector::ZeroVector;
			FRotator ViewRot = FRotator::ZeroRotator;
			PC->GetPlayerViewPoint(ViewLoc, ViewRot);

			const FVector Dir = ViewRot.Vector();
			const APawn* Pawn = PC->GetPawn();
			const FVector Start = Pawn ? ViewLoc + Dir * FVector::DotProduct(Pawn->GetActorLocation() - ViewLoc, Dir) : ViewLoc;
			const FVector End = Start + Dir * 10000.0;

			FCollisionQueryParams Params(SCENE_QUERY_STAT(HordeDamageProbe), /*bTraceComplex=*/true, Pawn);
			if (Pawn)
			{
				TArray<AActor*> Attached;
				Pawn->GetAttachedActors(Attached);
				Params.AddIgnoredActors(Attached);
			}
			TArray<FHitResult> Hits;
			World->LineTraceMultiByChannel(Hits, Start, End, Lyra_TraceChannel_Weapon, Params);

			UE_LOG(LogHordeReplication, Warning,
				TEXT("[Probe] NetMode=%d Start=%s Dir=%s Hits=%d (GE only applies to HitResult.GetActor() with an ASC)"),
				static_cast<int32>(World->GetNetMode()), *Start.ToString(), *Dir.ToString(), Hits.Num());

			for (int32 i = 0; i < Hits.Num(); ++i)
			{
				const FHitResult& Hit = Hits[i];
				AActor* HitActor = Hit.GetActor();
				UAbilitySystemComponent* HitASC = HitActor
					? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(HitActor) : nullptr;
				const AHordeDamageProxyActor* DamageProxy = Cast<AHordeDamageProxyActor>(HitActor);
				const UPrimitiveComponent* HitComp = Hit.GetComponent();

				UE_LOG(LogHordeReplication, Warning,
					TEXT("[Probe]   #%d Blocking=%d Dist=%.0f Actor=%s Class=%s Loc=%s NetID=%d ASC=%s WeaponResp=%d"),
					i, Hit.bBlockingHit ? 1 : 0, Hit.Distance,
					*GetNameSafe(HitActor),
					HitActor ? *HitActor->GetClass()->GetName() : TEXT("None"),
					*Hit.ImpactPoint.ToString(),
					DamageProxy ? DamageProxy->GetHordeNetID() : (Cast<AMassReplicationManager>(HitActor) ? Hit.Item : INDEX_NONE),
					*GetNameSafe(HitASC),
					HitComp ? static_cast<int32>(HitComp->GetCollisionResponseToChannel(Lyra_TraceChannel_Weapon)) : -1);
			}

			if (Hits.Num() == 0)
			{
				UE_LOG(LogHordeReplication, Warning,
					TEXT("[Probe]   no hit along the center of the local view"));
			}
		}));
}

AMassReplicationManager::AMassReplicationManager()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(30.0f);
	NetPriority = 3.0f;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bAllowTickOnDedicatedServer = false;
	ZombieVisuals = CreateDefaultSubobject<UHordeZombieVisuals>(TEXT("ZombieVisuals"));
	ZombieASC = CreateDefaultSubobject<ULyraAbilitySystemComponent>(TEXT("ZombieASC"));
	ZombieHealthSet = CreateDefaultSubobject<ULyraHealthSet>(TEXT("ZombieHealthSet"));
	// GE_Damage_Basic_SetByCaller modifies a captured source BaseDamage.
	ZombieCombatSet = CreateDefaultSubobject<ULyraCombatSet>(TEXT("ZombieCombatSet"));
	static ConstructorHelpers::FClassFinder<UGameplayEffect> MeleeGE(
		TEXT("/Game/GameplayEffects/Damage/GE_Damage_Basic_SetByCaller"));
	ZombieMeleeEffect = MeleeGE.Class;

	SwarmerISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SwarmerISM"));
	SpitterISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SpitterISM"));
	BruiserISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BruiserISM"));

	SwarmerISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SpitterISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BruiserISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	ReplicatedEntities.OwnerManager = this;
}

void AMassReplicationManager::BeginPlay()
{
	Super::BeginPlay();

	ZombieASC->InitAbilityActorInfo(this, this);
	if (HasAuthority())
	{
		ZombieHealthSet->OnHealthChanged.AddUObject(this, &ThisClass::OnZombieHealthChanged);
		if (!ZombieMeleeEffect)
		{
			UE_LOG(LogHordeAI, Error, TEXT("[Zombie] Missing ZombieMeleeEffect on %s. Melee damage is disabled."), *GetName());
		}
	}

	// ISM 组件在构造函数中创建，网格可在蓝图里指定
	if (SwarmerISM && SwarmerMesh)  { SwarmerISM->SetStaticMesh(SwarmerMesh); }
	if (SpitterISM && SpitterMesh)  { SpitterISM->SetStaticMesh(SpitterMesh); }
	if (BruiserISM && BruiserMesh)  { BruiserISM->SetStaticMesh(BruiserMesh); }
}

void AMassReplicationManager::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	TickClientVisualInterpolation(DeltaTime);
}

void AMassReplicationManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMassReplicationManager, ReplicatedEntities);
}

AMassReplicationManager* AMassReplicationManager::Get(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<AMassReplicationManager> It(const_cast<UWorld*>(World)); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

//==============================================================================
// Server
//==============================================================================

int32 AMassReplicationManager::RegisterServerEntity(EHordeEnemyType Type, const FVector& InitPos, float InitYaw, float MaxHealth, bool bZombie)
{
	const int32 NetID = NextNetID++;

	FHordeReplicatedMassItem Item;
	Item.NetID = NetID;
	Item.bZombie = bZombie;
	Item.EnemyType = Type;
	Item.Position = InitPos;
	Item.CompressedYaw = FRotator::CompressAxisToByte(InitYaw);
	Item.ActionState = EHordeAIActionState::Chase;
	Item.HealthQuantized = 255;

	const int32 Index = ReplicatedEntities.Items.Add(Item);
	ServerNetIDToIndexMap.Add(NetID, Index);
	ReplicatedEntities.MarkItemDirty(ReplicatedEntities.Items[Index]);
	// Standalone and listen servers do not receive their own FastArray callbacks.
	if (GetNetMode() != NM_DedicatedServer)
	{
		ApplyItemToVisual(Item);
	}

	// Only legacy StateTree agents have a replicated damage actor per entity.
	if (!bZombie)
	{
		SpawnDamageProxy(NetID, InitPos, MaxHealth);
	}

	return NetID;
}

void AMassReplicationManager::UpdateServerEntity(int32 NetID, const FVector& NewPos, float NewYaw, EHordeAIActionState NewState, float HealthRatio)
{
	int32* IndexPtr = ServerNetIDToIndexMap.Find(NetID);
	if (!IndexPtr)
	{
		return;
	}

	FHordeReplicatedMassItem& Item = ReplicatedEntities.Items[*IndexPtr];
	Item.Position = NewPos;
	Item.CompressedYaw = FRotator::CompressAxisToByte(NewYaw);
	Item.ActionState = NewState;
	Item.HealthQuantized = static_cast<uint8>(FMath::Clamp(HealthRatio, 0.0f, 1.0f) * 255.0f);
	ReplicatedEntities.MarkItemDirty(Item);

	if (GetNetMode() != NM_DedicatedServer)
	{
		ApplyItemToVisual(Item);
	}
}

void AMassReplicationManager::UnregisterServerEntity(int32 NetID)
{
	int32* FoundIndexPtr = ServerNetIDToIndexMap.Find(NetID);
	if (!FoundIndexPtr)
	{
		return;
	}

	const int32 IndexToRemove = *FoundIndexPtr;
	const int32 LastIndex = ReplicatedEntities.Items.Num() - 1;

	// RemoveAtSwap 会把最后一个元素换过来，必须修正它的索引映射
	if (IndexToRemove != LastIndex)
	{
		const int32 SwappedNetID = ReplicatedEntities.Items[LastIndex].NetID;
		ServerNetIDToIndexMap[SwappedNetID] = IndexToRemove;
	}

	ReplicatedEntities.Items.RemoveAtSwap(IndexToRemove);
	ServerNetIDToIndexMap.Remove(NetID);
	ReplicatedEntities.MarkArrayDirty();

	// 同步销毁 replicated 伤害代理，客户端 ActorChannel 会随之关闭。
	DestroyDamageProxy(NetID);
	ServerPendingDamage.Remove(NetID);
	PendingZombieDamage.Remove(NetID);

	// DS 上没有本地玩家，但 Listen Server 需要同步清理自己的视觉表
	if (GetNetMode() != NM_DedicatedServer)
	{
		OnClientEntityRemoved(NetID);
	}
}

UAbilitySystemComponent* AMassReplicationManager::GetAbilitySystemComponent() const
{
	return ZombieASC;
}

bool AMassReplicationManager::ApplyZombieMeleeDamage(APawn& Target, int32 AttackerID, const FVector& Origin, float Damage)
{
	if (!HasAuthority() || !ZombieMeleeEffect || !FMath::IsFinite(Damage) || Damage <= 0.f)
	{
		return false;
	}
	UAbilitySystemComponent* PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Target);
	const ULyraHealthComponent* Health = ULyraHealthComponent::FindHealthComponent(&Target);
	if (!PlayerASC || PlayerASC->GetAvatarActor() != &Target || !Health || Health->IsDeadOrDying() || Health->GetHealth() <= 0.f)
	{
		return false;
	}

	// Make the horde the instigator. The actor is stationary, so supply the
	// actual attacking entity's location for directional feedback and falloff.
	FGameplayEffectContextHandle Context = ZombieASC->MakeEffectContext();
	Context.AddOrigin(Origin);
	const FGameplayEffectSpecHandle Spec = ZombieASC->MakeOutgoingSpec(ZombieMeleeEffect, 1.f, Context);
	if (!Spec.IsValid())
	{
		UE_LOG(LogHordeAI, Warning, TEXT("[Zombie] Could not create melee spec for %s"), *GetNameSafe(ZombieMeleeEffect.Get()));
		return false;
	}
	Spec.Data->SetSetByCallerMagnitude(LyraGameplayTags::SetByCaller_Damage, Damage);
	const float PreviousHealth = Health->GetHealth();
	const FActiveGameplayEffectHandle Result = ZombieASC->ApplyGameplayEffectSpecToTarget(*Spec.Data, PlayerASC);
	UE_LOG(LogHordeAI, Log, TEXT("[Zombie] Melee NetID=%d Target=%s GE=%s HP=%.1f -> %.1f"),
		AttackerID, *GetNameSafe(&Target), *GetNameSafe(ZombieMeleeEffect.Get()), PreviousHealth,
		PlayerASC->GetNumericAttribute(ULyraHealthSet::GetHealthAttribute()));
	// Instant effects execute successfully without leaving an active handle.
	return Result.WasSuccessfullyApplied();
}

void AMassReplicationManager::OnZombieHealthChanged(AActor* InstigatorActor, AActor* Causer,
	const FGameplayEffectSpec* Spec, float Magnitude, float OldValue, float NewValue)
{
	// LyraDamageExecution has already applied team rules and distance falloff. Keep
	// the shared receiver ready for the next pellet even after a lethal impact.
	// Setting the base attribute does not execute another gameplay effect.
	if (!HasAuthority() || NewValue >= OldValue)
	{
		return;
	}
	ZombieASC->SetNumericAttributeBase(ULyraHealthSet::GetHealthAttribute(), ZombieHealthSet->GetMaxHealth());

	const FHitResult* Hit = Spec ? Spec->GetContext().GetHitResult() : nullptr;
	if (!Hit || Hit->GetActor() != this || !Hit->bBlockingHit || !FMath::IsFinite(Magnitude) || Magnitude <= 0.f)
	{
		return;
	}

	const int32* Index = ServerNetIDToIndexMap.Find(Hit->Item);
	if (!Index)
	{
		return;
	}
	const FHordeReplicatedMassItem& Zombie = ReplicatedEntities.Items[*Index];
	if (!Zombie.bZombie || Zombie.ActionState == EHordeAIActionState::Dead)
	{
		return;
	}

	// Do not depend on the client's transient capsule or its reusable mesh index.
	// Allow for a far agent's 5 Hz updates, interpolation and normal network delay.
	const FVector Offset = Hit->ImpactPoint - FVector(Zombie.Position);
	if (Offset.ContainsNaN() || Offset.SizeSquared2D() > FMath::Square(250.0) || Offset.Z < -10.0 || Offset.Z > 200.0)
	{
		return;
	}
	PendingZombieDamage.FindOrAdd(Zombie.NetID) += Magnitude;
}

float AMassReplicationManager::ConsumeZombieDamage(int32 NetID)
{
	float Damage = 0.f;
	PendingZombieDamage.RemoveAndCopyValue(NetID, Damage);
	return Damage;
}

//==============================================================================
// Lyra 伤害桥：DamageProxyActor <-> Mass Entity
//==============================================================================

AHordeDamageProxyActor* AMassReplicationManager::SpawnDamageProxy(int32 NetID, const FVector& Position, float MaxHealth)
{
	if (!HasAuthority() || !GetWorld())
	{
		return nullptr;
	}

	if (AHordeDamageProxyActor* Existing = DamageProxies.FindRef(NetID).Get())
	{
		return Existing;
	}

	UClass* ClassToSpawn = DamageProxyClass ? DamageProxyClass.Get() : AHordeDamageProxyActor::StaticClass();
	const FTransform SpawnTransform(FRotator::ZeroRotator, Position);

	// 关键：普通 SpawnActor 会立即触发 BeginPlay，那时 NetID / InitialMaxHealth / 位置
	// 都还是默认值，于是 [Init] 诊断显示 NetID=0、Registered=0、Loc=(0,0,0)，
	// ASC 也会按错误的 MaxHealth 初始化，且 HandleHealthChanged 的 NetID 判定不可靠。
	// 改用 Deferred，在 FinishSpawning（触发 BeginPlay）之前写入关联键，
	// 这样 replicated 初始 bunch 也带上正确的 NetID，客户端 OnRep 能立即注册。
	AHordeDamageProxyActor* Proxy = GetWorld()->SpawnActorDeferred<AHordeDamageProxyActor>(
		ClassToSpawn, SpawnTransform, /*Owner=*/nullptr, /*Instigator=*/nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Proxy)
	{
		UE_LOG(LogHordeReplication, Warning, TEXT("Failed to spawn damage proxy for NetID=%d"), NetID);
		return nullptr;
	}

	// Deferred 阶段只能写普通 UPROPERTY（InitialMaxHealth / HordeNetID），
	// 绝不能碰 ASC 属性：此时 InitializeComponents() 尚未执行，
	// SpawnedAttributes 为空，SetNumericAttributeBase 会触发
	// GameplayEffect.cpp 的 "Unable to get attribute set" ensureMsgf 断言。
	// 属性初始化由 AHordeDamageProxyActor::PostInitializeComponents() 完成。
	Proxy->SetInitialMaxHealth(MaxHealth);
	Proxy->SetHordeNetID(NetID);
	DamageProxies.Add(NetID, Proxy);

	UGameplayStatics::FinishSpawningActor(Proxy, SpawnTransform);

	UE_LOG(LogHordeReplication, Verbose, TEXT("Spawned damage proxy NetID=%d MaxHealth=%.1f at %s"),
		NetID, MaxHealth, *Position.ToString());
	return Proxy;
}

void AMassReplicationManager::UpdateDamageProxyTransform(int32 NetID, const FVector& Position, float Yaw)
{
	if (!HasAuthority())
	{
		return;
	}

	if (AHordeDamageProxyActor* Proxy = DamageProxies.FindRef(NetID).Get())
	{
		Proxy->SetActorLocationAndRotation(Position, FRotator(0.0f, Yaw, 0.0f));
	}
}

void AMassReplicationManager::DestroyDamageProxy(int32 NetID)
{
	if (AHordeDamageProxyActor* Proxy = DamageProxies.FindRef(NetID).Get())
	{
		Proxy->Destroy();
	}
	DamageProxies.Remove(NetID);
}

void AMassReplicationManager::RegisterDamageProxy(int32 NetID, AHordeDamageProxyActor* Proxy)
{
	if (NetID != 0 && Proxy)
	{
		DamageProxies.Add(NetID, Proxy);
	}
}

void AMassReplicationManager::ReportDamage(int32 NetID, float NewHealth, float MaxHealth)
{
	if (!HasAuthority())
	{
		return;
	}

	FHordePendingDamage& Pending = ServerPendingDamage.FindOrAdd(NetID);
	Pending.Health = NewHealth;
	Pending.MaxHealth = MaxHealth;
}

bool AMassReplicationManager::ConsumeDamage(int32 NetID, float& OutHealth, float& OutMaxHealth)
{
	FHordePendingDamage Pending;
	if (!ServerPendingDamage.RemoveAndCopyValue(NetID, Pending))
	{
		return false;
	}

	OutHealth = Pending.Health;
	OutMaxHealth = Pending.MaxHealth;
	return true;
}

void AMassReplicationManager::ApplyTestDamage(float Amount)
{
	if (!HasAuthority())
	{
		UE_LOG(LogHordeReplication, Warning,
			TEXT("horde.Damage.Test: must be run on the server (Role=%d, NetMode=%d)"),
			static_cast<int32>(GetLocalRole()), static_cast<int32>(GetNetMode()));
		return;
	}

	int32 Count = 0;
	for (auto& Pair : DamageProxies)
	{
		if (AHordeDamageProxyActor* Proxy = Pair.Value.Get())
		{
			Proxy->ApplyTestDamage(Amount);
			++Count;
		}
	}

	UE_LOG(LogHordeReplication, Warning,
		TEXT("horde.Damage.Test: applied %.1f damage to %d proxy(ies); NetMode=%d"),
		Amount, Count, static_cast<int32>(GetNetMode()));
}

void AMassReplicationManager::DumpDamageProxies() const
{
	UE_LOG(LogHordeReplication, Warning,
		TEXT("horde.Damage.Dump: NetMode=%d Authority=%d Role=%d Proxies=%d Items=%d Visuals=%d"),
		static_cast<int32>(GetNetMode()), HasAuthority() ? 1 : 0,
		static_cast<int32>(GetLocalRole()), DamageProxies.Num(),
		ReplicatedEntities.Items.Num(), ClientVisualMap.Num());

	for (const auto& Pair : DamageProxies)
	{
		if (const AHordeDamageProxyActor* Proxy = Pair.Value.Get())
		{
			UE_LOG(LogHordeReplication, Warning, TEXT("  NetID=%d %s"),
				Pair.Key, *Proxy->GetDebugStateString());
		}
		else
		{
			UE_LOG(LogHordeReplication, Warning, TEXT("  NetID=%d <stale proxy pointer>"), Pair.Key);
		}
	}
}

//==============================================================================
// Client callbacks
//==============================================================================

void AMassReplicationManager::OnClientEntityAdded(const FHordeReplicatedMassItem& Item)
{
	ApplyItemToVisual(Item);
}

void AMassReplicationManager::OnClientEntityChanged(const FHordeReplicatedMassItem& Item)
{
	ApplyItemToVisual(Item);
}

void AMassReplicationManager::OnClientEntityRemoved(int32 NetID)
{
	FHordeClientVisualState* VisualState = ClientVisualMap.Find(NetID);
	if (!VisualState)
	{
		return;
	}

	if (VisualState->bZombie)
	{
		ZombieVisuals->HideZombie(NetID);
	}
	if (VisualState->HydratedProxyActor.IsValid())
	{
		ReleaseProxy(VisualState->HydratedProxyActor.Get());
	}
	if (VisualState->ISMInstanceIndex != INDEX_NONE)
	{
		ReleaseISMInstance(VisualState->EnemyType, VisualState->ISMInstanceIndex);
	}

	ClientVisualMap.Remove(NetID);
	DamageProxies.Remove(NetID);
}

void AMassReplicationManager::ApplyItemToVisual(const FHordeReplicatedMassItem& Item)
{
	FHordeClientVisualState& Visual = ClientVisualMap.FindOrAdd(Item.NetID);
	Visual.bZombie = Item.bZombie;
	Visual.EnemyType = Item.EnemyType;
	Visual.ActionState = Item.ActionState;
	Visual.TargetLocation = FVector(Item.Position);
	Visual.TargetYaw = FRotator::DecompressAxisFromByte(Item.CompressedYaw);
	Visual.HealthRatio = Item.HealthQuantized / 255.0f;

	// 首帧必须把插值起点放在真实出生点，否则强制高模模式下怪物会从 (0,0,0) 飞过来。
	if (!Visual.bInitialized)
	{
		Visual.CurrentLocation = Visual.TargetLocation;
		Visual.CurrentYaw = Visual.TargetYaw;
		Visual.bInitialized = true;
	}

	if (Item.bZombie)
	{
		return;
	}

	// 强制高模时完全不分配 ISM 实例，避免无网格的 ISM 参与批量更新。
	if (!bForceHighResProxy && Visual.ISMInstanceIndex == INDEX_NONE)
	{
		const FTransform InitialTransform(FRotator(0.0f, Visual.TargetYaw, 0.0f), Visual.TargetLocation);
		Visual.ISMInstanceIndex = AcquireISMInstance(Item.EnemyType, InitialTransform);
	}

	// 客户端兜底：FastArray 条目可能早于 DamageProxy 的 OnRep_NetID 到达，
	// 或 DamageProxy BeginPlay 时 Manager 还没就绪。按 NetID 扫一次世界补注册，
	// 保证武器射线命中用的碰撞体一定能被视觉插值驱动。
	if (GetNetMode() != NM_DedicatedServer && !DamageProxies.Contains(Item.NetID))
	{
		for (TActorIterator<AHordeDamageProxyActor> It(GetWorld()); It; ++It)
		{
			if (It->GetHordeNetID() == Item.NetID)
			{
				DamageProxies.Add(Item.NetID, *It);
				break;
			}
		}
	}
}

//==============================================================================
// Client visual
//==============================================================================

void AMassReplicationManager::TickClientVisualInterpolation(float DeltaTime)
{
	if (ClientVisualMap.IsEmpty())
	{
		return;
	}

	FVector LocalPlayerLocation = FVector::ZeroVector;
	if (GetWorld())
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (APawn* Pawn = PC->GetPawn())
			{
				LocalPlayerLocation = Pawn->GetActorLocation();
			}
		}
	}

	// 每兵种一份定长数组：下标 == ISM 实例下标，保证批量提交不打乱映射
	TArray<FTransform> SwarmerTransforms;
	TArray<FTransform> SpitterTransforms;
	TArray<FTransform> BruiserTransforms;
	TArray<FTransform>* TypeTransforms[3] = { &SwarmerTransforms, &SpitterTransforms, &BruiserTransforms };
	UInstancedStaticMeshComponent* TypeISMs[3] = { SwarmerISM, SpitterISM, BruiserISM };

	for (int32 TypeIndex = 0; TypeIndex < 3; ++TypeIndex)
	{
		if (TypeISMs[TypeIndex])
		{
			TypeTransforms[TypeIndex]->Init(MakeHiddenTransform(), TypeISMs[TypeIndex]->GetInstanceCount());
		}
	}

	for (auto& Pair : ClientVisualMap)
	{
		FHordeClientVisualState& State = Pair.Value;

		// 位置：按服务器采样点做指数平滑，得到每帧连续的位移。
		const FVector PreviousLocation = State.CurrentLocation;
		State.CurrentLocation = FMath::VInterpTo(
			State.CurrentLocation, State.TargetLocation, DeltaTime, VisualLocationInterpSpeed);

		// 朝向：不要直接追服务器的离散 CompressedYaw（采样频率有限），
		// 否则会「转一下、停一下」，且朝向瞬间到位、位置还在滑行，出现侧滑。
		// 改用插值后的实际位移方向：它每帧都连续，再用有限角速度追踪。
		// 静止/攻击时才慢速收敛到服务器朝向，保证面向玩家。
		const FVector MoveDelta = State.CurrentLocation - PreviousLocation;
		const bool bVisuallyMoving = MoveDelta.SizeSquared2D() > FMath::Square(YawFromMovementThreshold);
		const float DesiredYaw = bVisuallyMoving ? MoveDelta.Rotation().Yaw : State.TargetYaw;
		const float TurnRate = bVisuallyMoving ? VisualTurnRate : IdleTurnRate;
		State.CurrentYaw = FMath::FixedTurn(State.CurrentYaw, DesiredYaw, DeltaTime * TurnRate);

		if (State.bZombie)
		{
			ZombieVisuals->ShowZombie(Pair.Key, State.CurrentLocation, State.CurrentYaw, State.ActionState, State.HealthRatio,
				FVector::DistSquared(State.CurrentLocation, LocalPlayerLocation));
			continue;
		}

		// 伤害代理的碰撞体跟随插值后的视觉位置，保证「看到的模型」和「能打中的碰撞体」重合。
		// Dedicated Server 不跑本 Tick，代理位置由 Mass Processor 直接驱动。
		AHordeDamageProxyActor* DamageProxy = DamageProxies.FindRef(Pair.Key).Get();
		if (!DamageProxy)
		{
			// 客户端 DamageProxy 的 BeginPlay / OnRep 可能早于 Manager 就绪，导致
			// RegisterWithManager 一次失败后再也不重试，碰撞体会永远停在 (0,0,0)，
			// 射线自然打不到怪物。只要映射缺失就扫一次世界补注册（成功即不再扫）。
			for (TActorIterator<AHordeDamageProxyActor> It(GetWorld()); It; ++It)
			{
				if (It->GetHordeNetID() == Pair.Key)
				{
					DamageProxy = *It;
					DamageProxies.Add(Pair.Key, *It);
					break;
				}
			}
		}

		if (DamageProxy)
		{
			DamageProxy->ApplyClientVisualTransform(State.CurrentLocation, State.CurrentYaw);
		}

		UpdateEntityHydrationState(Pair.Key, State, LocalPlayerLocation);

		if (State.ISMInstanceIndex == INDEX_NONE || State.HydratedProxyActor.IsValid())
		{
			continue; // 升维中，ISM 槽位保持零缩放
		}

		const int32 TypeIndex = FMath::Clamp(static_cast<int32>(State.EnemyType), 0, 2);
		TArray<FTransform>* Transforms = TypeTransforms[TypeIndex];
		if (Transforms && State.ISMInstanceIndex < Transforms->Num())
		{
			(*Transforms)[State.ISMInstanceIndex] =
				FTransform(FRotator(0.0f, State.CurrentYaw, 0.0f), State.CurrentLocation);
		}
	}

	ZombieVisuals->FinishFrame();

	// 单次批量提交至 GPU 缓冲，避免逐实例触发渲染线程脏标记
	for (int32 TypeIndex = 0; TypeIndex < 3; ++TypeIndex)
	{
		if (UInstancedStaticMeshComponent* ISM = TypeISMs[TypeIndex])
		{
			const TArray<FTransform>& Transforms = *TypeTransforms[TypeIndex];
			if (!Transforms.IsEmpty())
			{
				ISM->BatchUpdateInstancesTransforms(0, Transforms, true, true, false);
			}
		}
	}
}

void AMassReplicationManager::UpdateEntityHydrationState(int32 NetID, FHordeClientVisualState& VisualState, const FVector& LocalPlayerLoc)
{
	const bool bNeedsProxy = bForceHighResProxy
		|| VisualState.ActionState == EHordeAIActionState::Dead
		|| FVector::Dist2D(VisualState.CurrentLocation, LocalPlayerLoc) <= HydrationDistanceThreshold;

	if (bNeedsProxy && !VisualState.HydratedProxyActor.IsValid())
	{
		if (AHordeProxyActor* Proxy = AcquireProxy())
		{
			VisualState.HydratedProxyActor = Proxy;
			SetISMInstanceHidden(VisualState.EnemyType, VisualState.ISMInstanceIndex, true);
		}
	}
	else if (!bNeedsProxy && VisualState.HydratedProxyActor.IsValid())
	{
		ReleaseProxy(VisualState.HydratedProxyActor.Get());
		VisualState.HydratedProxyActor = nullptr;
		SetISMInstanceHidden(VisualState.EnemyType, VisualState.ISMInstanceIndex, false);
	}

	if (AHordeProxyActor* Proxy = VisualState.HydratedProxyActor.Get())
	{
		Proxy->ApplyVisual(VisualState.EnemyType, VisualState.ActionState, VisualState.CurrentLocation, VisualState.CurrentYaw);
	}
}

UInstancedStaticMeshComponent* AMassReplicationManager::GetISMForType(EHordeEnemyType Type) const
{
	switch (Type)
	{
	case EHordeEnemyType::Spitter: return SpitterISM;
	case EHordeEnemyType::Bruiser: return BruiserISM;
	default:                       return SwarmerISM;
	}
}

int32 AMassReplicationManager::AcquireISMInstance(EHordeEnemyType Type, const FTransform& Transform)
{
	UInstancedStaticMeshComponent* ISM = GetISMForType(Type);
	if (!ISM)
	{
		return INDEX_NONE;
	}

	const uint8 TypeKey = static_cast<uint8>(Type);
	if (TArray<int32>* FreeList = FreeISMIndices.Find(TypeKey))
	{
		if (!FreeList->IsEmpty())
		{
			const int32 ReusedIndex = FreeList->Pop(EAllowShrinking::No);
			ISM->UpdateInstanceTransform(ReusedIndex, Transform, true, true, false);
			return ReusedIndex;
		}
	}

	return ISM->AddInstance(Transform, true);
}

void AMassReplicationManager::ReleaseISMInstance(EHordeEnemyType Type, int32 InstanceIndex)
{
	if (InstanceIndex == INDEX_NONE)
	{
		return;
	}

	SetISMInstanceHidden(Type, InstanceIndex, true);
	FreeISMIndices.FindOrAdd(static_cast<uint8>(Type)).Add(InstanceIndex);
}

void AMassReplicationManager::SetISMInstanceHidden(EHordeEnemyType Type, int32 InstanceIndex, bool bShouldHide)
{
	UInstancedStaticMeshComponent* ISM = GetISMForType(Type);
	if (!ISM || InstanceIndex == INDEX_NONE || InstanceIndex >= ISM->GetInstanceCount())
	{
		return;
	}

	if (bShouldHide)
	{
		FTransform CurrentTransform;
		ISM->GetInstanceTransform(InstanceIndex, CurrentTransform, true);
		CurrentTransform.SetScale3D(FVector::ZeroVector);
		ISM->UpdateInstanceTransform(InstanceIndex, CurrentTransform, true, true, false);
	}
	// bShouldHide == false 时无需单独处理：下一次批量提交会用正常缩放覆盖该槽位
}

AHordeProxyActor* AMassReplicationManager::AcquireProxy()
{
	for (AHordeProxyActor* Proxy : ProxyPool)
	{
		if (Proxy && !Proxy->IsPoolActive())
		{
			Proxy->SetPoolActive(true);
			Proxy->SetActorHiddenInGame(false);
			return Proxy;
		}
	}

	if (!GetWorld())
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UClass* ClassToSpawn = ProxyActorClass ? ProxyActorClass.Get() : AHordeProxyActor::StaticClass();
	AHordeProxyActor* Proxy = GetWorld()->SpawnActor<AHordeProxyActor>(ClassToSpawn, Params);
	if (Proxy)
	{
		Proxy->SetPoolActive(true);
		ProxyPool.Add(Proxy);
		UE_LOG(LogHordeReplication, Verbose, TEXT("Proxy pool grown to %d"), ProxyPool.Num());
	}
	return Proxy;
}

void AMassReplicationManager::ReleaseProxy(AHordeProxyActor* Proxy)
{
	if (!Proxy)
	{
		return;
	}

	Proxy->SetPoolActive(false);
	Proxy->SetActorHiddenInGame(true);
}

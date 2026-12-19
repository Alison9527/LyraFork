// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Actor.h"
#include "Teams/LyraTeamAgentInterface.h"

#include "Mass/HordeMassReplicationTypes.h"
#include "MassReplicationManager.generated.h"

class AHordeProxyActor;
class AHordeDamageProxyActor;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UHordeZombieVisuals;
class ULyraAbilitySystemComponent;
class ULyraCombatSet;
class ULyraHealthSet;
class UGameplayEffect;
struct FGameplayEffectSpec;

/** 服务端等待 Mass Processor 消费的一次伤害上报 */
struct FHordePendingDamage
{
	float Health = 0.0f;
	float MaxHealth = 0.0f;
};

/** 客户端本地视觉插值与表现句柄 */
struct FHordeClientVisualState
{
	bool bZombie = false;
	EHordeEnemyType EnemyType = EHordeEnemyType::Swarmer;
	EHordeAIActionState ActionState = EHordeAIActionState::Chase;

	FVector CurrentLocation = FVector::ZeroVector;
	FVector TargetLocation = FVector::ZeroVector;

	float CurrentYaw = 0.0f;
	float TargetYaw = 0.0f;

	/** 远/中距离使用的 ISM 实例索引；INDEX_NONE 表示尚未分配 */
	int32 ISMInstanceIndex = INDEX_NONE;

	/** 近距离升维时绑定的对象池代理 Actor */
	TWeakObjectPtr<AHordeProxyActor> HydratedProxyActor = nullptr;

	/** 是否已用第一条复制数据初始化插值起点，避免从世界原点飞过来 */
	bool bInitialized = false;

	/** 0~1，来自 FastArray 的 HealthQuantized；供血条 / 命中反馈使用 */
	float HealthRatio = 1.0f;
};

/**
 * 全图唯一的海量实体复制管理器。
 * 关闭距离裁剪（bAlwaysRelevant），内部按玩家视距自行做 LOD 频率控制。
 */
UCLASS()
class HORDEPVERUNTIME_API AMassReplicationManager : public AActor, public IAbilitySystemInterface, public ILyraTeamAgentInterface
{
	GENERATED_BODY()

public:
	AMassReplicationManager();

	//~AActor interface
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~End of AActor interface

	/** 获取当前世界单例 */
	static AMassReplicationManager* Get(const UWorld* World);

	// The horde is a single GAS source and team. Individual health lives in Mass.
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	virtual FGenericTeamId GetGenericTeamId() const override { return FGenericTeamId(1); }
	virtual FOnLyraTeamIndexChangedDelegate* GetOnTeamIndexChangedDelegate() override { return &TeamChanged; }
	bool ApplyZombieMeleeDamage(APawn& Target, int32 AttackerID, const FVector& Origin, float Damage);
	float ConsumeZombieDamage(int32 NetID);

	//=========================================================================
	// Server 端数据写入接口（由 MassProcessor 调用）
	//=========================================================================
	int32 RegisterServerEntity(EHordeEnemyType Type, const FVector& InitPos, float InitYaw, float MaxHealth, bool bZombie = false);
	void UpdateServerEntity(int32 NetID, const FVector& NewPos, float NewYaw, EHordeAIActionState NewState, float HealthRatio);
	void UnregisterServerEntity(int32 NetID);

	/** 尸体停留时长（秒），死亡后延迟销毁 Entity 并回收代理 */
	float GetCorpseLifetime() const { return CorpseLifetime; }

	//-------------------------------------------------------------------------
	// Lyra 伤害桥：DamageProxyActor <-> Mass Entity
	//-------------------------------------------------------------------------

	/** 服务端：为某个 NetID 生成（或复用）伤害代理 Actor */
	AHordeDamageProxyActor* SpawnDamageProxy(int32 NetID, const FVector& Position, float MaxHealth);

	/** 服务端：每帧把代理碰撞体放到 Entity 的真实位置 */
	void UpdateDamageProxyTransform(int32 NetID, const FVector& Position, float Yaw);

	/** 服务端：销毁伤害代理（UnregisterServerEntity 会自动调用） */
	void DestroyDamageProxy(int32 NetID);

	/** 两端：DamageProxy 用 replicated NetID 把自己登记进映射表 */
	void RegisterDamageProxy(int32 NetID, AHordeDamageProxyActor* Proxy);

	/** 服务端：LyraHealthComponent 回调上报当前血量 */
	void ReportDamage(int32 NetID, float NewHealth, float MaxHealth);

	/** 服务端：MassProcessor 每帧消费一次伤害，取出并清空 */
	bool ConsumeDamage(int32 NetID, float& OutHealth, float& OutMaxHealth);

	/** 调试：绕过武器射线，对所有伤害代理施加一次 Lyra 官方伤害 GE。只在权威端生效 */
	void ApplyTestDamage(float Amount);

	/** 调试：打印所有伤害代理的完整状态 */
	void DumpDamageProxies() const;

	//=========================================================================
	// Client 端表现响应回调（由 FHordeReplicatedMassItem 调用）
	//=========================================================================
	void OnClientEntityAdded(const FHordeReplicatedMassItem& Item);
	void OnClientEntityChanged(const FHordeReplicatedMassItem& Item);
	void OnClientEntityRemoved(int32 NetID);

protected:
	/** 客户端每帧平滑插值并批量刷新 ISM Transform */
	void TickClientVisualInterpolation(float DeltaTime);

	/** 近距离 / 死亡时在高模 Proxy 与 ISM 之间切换 */
	void UpdateEntityHydrationState(int32 NetID, FHordeClientVisualState& VisualState, const FVector& LocalPlayerLoc);

	/** 把一条复制数据写入本地视觉表（客户端回调与 Listen Server 共用） */
	void ApplyItemToVisual(const FHordeReplicatedMassItem& Item);

	UInstancedStaticMeshComponent* GetISMForType(EHordeEnemyType Type) const;
	int32 AcquireISMInstance(EHordeEnemyType Type, const FTransform& Transform);
	void ReleaseISMInstance(EHordeEnemyType Type, int32 InstanceIndex);
	void SetISMInstanceHidden(EHordeEnemyType Type, int32 InstanceIndex, bool bShouldHide);

	AHordeProxyActor* AcquireProxy();
	void ReleaseProxy(AHordeProxyActor* Proxy);

protected:
	void OnZombieHealthChanged(AActor* InstigatorActor, AActor* Causer, const FGameplayEffectSpec* Spec,
		float Magnitude, float OldValue, float NewValue);

	UPROPERTY(VisibleAnywhere, Category = "Horde|Damage")
	TObjectPtr<ULyraAbilitySystemComponent> ZombieASC;

	UPROPERTY()
	TObjectPtr<ULyraHealthSet> ZombieHealthSet;

	UPROPERTY()
	TObjectPtr<ULyraCombatSet> ZombieCombatSet;

	/** Instant Lyra damage effect accepting SetByCaller.Damage. */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage")
	TSubclassOf<UGameplayEffect> ZombieMeleeEffect;

	UPROPERTY()
	FOnLyraTeamIndexChangedDelegate TeamChanged;

	// Sum all impacts, including multiple pellets between two Mass steps.
	TMap<int32, float> PendingZombieDamage;

	UPROPERTY(Replicated)
	FHordeReplicatedMassArray ReplicatedEntities;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Representation")
	TObjectPtr<UHordeZombieVisuals> ZombieVisuals;

	/** Server: NetID -> ReplicatedEntities.Items 数组下标 */
	TMap<int32, int32> ServerNetIDToIndexMap;
	int32 NextNetID = 1;

	/** Client: NetID -> 视觉状态 */
	TMap<int32, FHordeClientVisualState> ClientVisualMap;

	/** Client: 回收的 ISM 实例下标，按兵种分桶复用 */
	TMap<uint8, TArray<int32>> FreeISMIndices;

	/** Client: 高模代理对象池 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AHordeProxyActor>> ProxyPool;

	/** 两端：NetID -> 伤害代理。服务端持有 spawn 出来的 Actor，客户端由 OnRep_NetID 注册 */
	TMap<int32, TWeakObjectPtr<AHordeDamageProxyActor>> DamageProxies;

	/** 服务端：NetID -> 待 Mass Processor 消费的伤害 */
	TMap<int32, FHordePendingDamage> ServerPendingDamage;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Representation")
	TObjectPtr<UInstancedStaticMeshComponent> SwarmerISM;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Representation")
	TObjectPtr<UInstancedStaticMeshComponent> SpitterISM;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Representation")
	TObjectPtr<UInstancedStaticMeshComponent> BruiserISM;

	/** 可由蓝图指定；不指定时只有实例变换，没有可见网格 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<UStaticMesh> SwarmerMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<UStaticMesh> SpitterMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<UStaticMesh> BruiserMesh;

	/**
	 * 调试期开关：true 时所有实体始终使用高模 Proxy 显示，跳过 ISM 远距离路径。
	 * 验证单个怪物追击时保持开启；正式大规模时关闭，并给三个 ISM 配 StaticMesh。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	bool bForceHighResProxy = true;

	/** 可派生蓝图覆盖怪物模型与动画；为空时使用 C++ 默认 AHordeProxyActor */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TSubclassOf<AHordeProxyActor> ProxyActorClass;

	/** 移动时朝向追踪的最大角速度（度/秒）。默认 180，越大转身越硬。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation|Smoothing", meta = (ClampMin = "1.0"))
	float VisualTurnRate = 180.0f;

	/** 静止 / 攻击时朝服务器朝向收敛的角速度（度/秒） */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation|Smoothing", meta = (ClampMin = "1.0"))
	float IdleTurnRate = 90.0f;

	/** 每帧位移超过该值（cm）才用移动方向推导朝向，避免到位后方向抖动 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation|Smoothing", meta = (ClampMin = "0.1"))
	float YawFromMovementThreshold = 2.0f;

	/** 客户端位置的指数平滑速度 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation|Smoothing", meta = (ClampMin = "1.0"))
	float VisualLocationInterpSpeed = 15.0f;

	/** 升维阈值（800cm = 8m），仅在 bForceHighResProxy == false 时生效 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation", meta = (ClampMin = "0.0"))
	float HydrationDistanceThreshold = 800.0f;

	/** 死亡后尸体 / 伤害代理保留时长（秒），给客户端留出死亡动画时间 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage", meta = (ClampMin = "0.1"))
	float CorpseLifetime = 2.5f;

	/** 可派生蓝图覆盖伤害代理（换怪物模型 / 物理资产 / 碰撞体尺寸） */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage")
	TSubclassOf<AHordeDamageProxyActor> DamageProxyClass;
};

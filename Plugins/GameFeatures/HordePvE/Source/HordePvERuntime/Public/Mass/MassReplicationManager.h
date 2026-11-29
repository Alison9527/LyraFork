// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Mass/HordeMassReplicationTypes.h"
#include "MassReplicationManager.generated.h"

class AHordeProxyActor;
class UInstancedStaticMeshComponent;
class UStaticMesh;

/** 客户端本地视觉插值与表现句柄 */
struct FHordeClientVisualState
{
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
};

/**
 * 全图唯一的海量实体复制管理器。
 * 关闭距离裁剪（bAlwaysRelevant），内部按玩家视距自行做 LOD 频率控制。
 */
UCLASS()
class HORDEPVERUNTIME_API AMassReplicationManager : public AActor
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

	//=========================================================================
	// Server 端数据写入接口（由 MassProcessor 调用）
	//=========================================================================
	int32 RegisterServerEntity(EHordeEnemyType Type, const FVector& InitPos, float InitYaw, float MaxHealth);
	void UpdateServerEntity(int32 NetID, const FVector& NewPos, float NewYaw, EHordeAIActionState NewState, float HealthRatio);
	void UnregisterServerEntity(int32 NetID);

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
	UPROPERTY(Replicated)
	FHordeReplicatedMassArray ReplicatedEntities;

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

	/** 升维阈值（800cm = 8m） */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation", meta = (ClampMin = "0.0"))
	float HydrationDistanceThreshold = 800.0f;
};

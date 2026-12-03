// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassMovementTypes.h"
#include "MassStateTreeTypes.h"

#include "HordeChasePlayerTask.generated.h"

struct FStateTreeExecutionContext;
struct FStateTreeLinker;
struct FTransformFragment;
struct FMassMoveTargetFragment;
struct FAgentRadiusFragment;
struct FAgentHeightFragment;
struct FMassMovementParameters;
struct FMassDesiredMovementFragment;
struct FMassNavMeshCachedPathFragment;
struct FMassNavMeshShortPathFragment;
struct FHordeTargetFragment;

/**
 * 持续追击任务的实例参数。
 * 与引擎 FMassNavMeshPathFollowTaskInstanceData 对应，但不需要绑定 TargetLocation：
 * 目标位置直接来自 FHordeTargetFragment（由 Evaluator 每帧刷新）。
 */
USTRUCT()
struct FHordeChasePlayerTaskInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Parameter)
	FMassMovementStyleRef MovementStyle;

	UPROPERTY(EditAnywhere, Category = Parameter)
	float SpeedScale = 1.f;

	/** 走廊最大宽度 */
	UPROPERTY(EditAnywhere, Category = Parameter)
	float CorridorWidth = 600.f;

	/** 走廊相对 NavMesh 边界的内缩量 */
	UPROPERTY(EditAnywhere, Category = Parameter)
	float OffsetFromBoundaries = 10.f;

	/** 判定到达路径终点的距离 */
	UPROPERTY(EditAnywhere, Category = Parameter)
	float EndDistanceThreshold = 20.f;

	/** 玩家移动超过该距离就重新寻路，避免每帧重规划 */
	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0.0"))
	float RepathDistanceThreshold = 100.f;

	/** 路径失败或完成后，最短等待多久再重试。 */
	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0.05"))
	float RepathRetryInterval = 0.5f;
};

/**
 * 持续追击任务（替代 NavMesh Path Follow）。
 *
 * 与引擎 NavMesh Path Follow 的关键区别：
 * - 引擎任务在 ShortPathFragment.IsDone() 时返回 Succeeded，若状态上挂了
 *   On State Completed → Idle 过渡，就会立刻切进 NavMesh Stand，移动归零。
 * - 本任务 Tick 永远返回 Running，状态永不自然完成，因此不会触发任何
 *   On State Completed 过渡；目标变化或路径走完时直接重新寻路。
 * - 目标位置读 FHordeTargetFragment（Mass Fragment 实时数据），不依赖
 *   StateTree 参数绑定（绑定默认只在状态进入时拷贝一次）。
 */
USTRUCT(meta = (DisplayName = "Horde Chase Player"))
struct HORDEPVERUNTIME_API FHordeChasePlayerTask : public FMassStateTreeTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FHordeChasePlayerTaskInstanceData;

protected:
	virtual bool Link(FStateTreeLinker& Linker) override;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;

	/** 请求一条从实体当前位置到目标位置的新路径，并启动 Move 动作 */
	bool RequestPath(FStateTreeExecutionContext& Context, const FVector& TargetPosition) const;

	/** 沿已缓存的走廊续一段短路径 */
	bool UpdateShortPath(FStateTreeExecutionContext& Context) const;

	TStateTreeExternalDataHandle<FTransformFragment> TransformHandle;
	TStateTreeExternalDataHandle<FMassMoveTargetFragment> MoveTargetHandle;
	TStateTreeExternalDataHandle<FAgentRadiusFragment> AgentRadiusHandle;
	TStateTreeExternalDataHandle<FAgentHeightFragment> AgentHeightHandle;
	TStateTreeExternalDataHandle<FMassDesiredMovementFragment> DesiredMovementHandle;
	TStateTreeExternalDataHandle<FMassMovementParameters> MovementParamsHandle;
	TStateTreeExternalDataHandle<FMassNavMeshCachedPathFragment> CachedPathHandle;
	TStateTreeExternalDataHandle<FMassNavMeshShortPathFragment> ShortPathHandle;
	TStateTreeExternalDataHandle<FHordeTargetFragment> TargetFragmentHandle;
};

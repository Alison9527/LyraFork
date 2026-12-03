// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassNavigationTypes.h"
#include "MassStateTreeTypes.h"

#include "HordeStateTreeEvaluators.generated.h"

struct FStateTreeExecutionContext;
struct FTransformFragment;
struct FHordeTargetFragment;
struct FHordeAIStateFragment;
class UHordePlayerTargetSubsystem;

namespace UE::MassBehavior
{
struct FStateTreeDependencyBuilder;
}

USTRUCT()
struct FHordeFindNearestPlayerEvaluatorInstanceData
{
	GENERATED_BODY()

	/** 超过该距离的玩家视为无目标 */
	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0.0"))
	float MaxTargetDistance = 4000.0f;

	/** 目标位置刷新间隔（秒） */
	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0.05"))
	float RefreshInterval = 0.25f;

	UPROPERTY(EditAnywhere, Category = Output)
	FMassTargetLocation TargetLocation;

	UPROPERTY(EditAnywhere, Category = Output)
	bool bHasTarget = false;

	UPROPERTY(EditAnywhere, Category = Output)
	float DistanceToTarget = MAX_flt;

	/** 距离下次刷新剩余时间（内部用） */
	UPROPERTY()
	float TimeUntilRefresh = 0.0f;
};

/**
 * 每 0.25s 刷新一次最近玩家位置，写入 FHordeTargetFragment 与实例数据。
 * 输出 TargetLocation 供 NavMesh Path Follow 任务绑定。
 */
USTRUCT(meta = (DisplayName = "Horde Find Nearest Player"))
struct HORDEPVERUNTIME_API FHordeFindNearestPlayerEvaluator : public FMassStateTreeEvaluatorBase
{
	GENERATED_BODY()

	using FInstanceDataType = FHordeFindNearestPlayerEvaluatorInstanceData;

protected:
	virtual bool Link(FStateTreeLinker& Linker) override;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual void Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void GetDependencies(UE::MassBehavior::FStateTreeDependencyBuilder& Builder) const override;

	TStateTreeExternalDataHandle<FTransformFragment> TransformHandle;
	TStateTreeExternalDataHandle<UHordePlayerTargetSubsystem> PlayerTargetSubsystemHandle;
	TStateTreeExternalDataHandle<FHordeTargetFragment> TargetFragmentHandle;
	TStateTreeExternalDataHandle<FHordeAIStateFragment> AIStateFragmentHandle;
};

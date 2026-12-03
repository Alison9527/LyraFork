// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassEntityTypes.h"
#include "MassNavigationTypes.h"

#include "HordeMassAIFragments.generated.h"

/**
 * 怪物当前追击目标（服务端 Mass 实体使用）。
 * 由 StateTree Evaluator 写入，NavMesh Path Follow 任务与距离条件读取。
 */
USTRUCT()
struct HORDEPVERUNTIME_API FHordeTargetFragment : public FMassFragment
{
	GENERATED_BODY()

	/** 目标位置（EndOfPathPosition 为玩家位置，供寻路任务绑定） */
	FMassTargetLocation TargetLocation;

	/** 是否存在有效目标 */
	UPROPERTY()
	bool bHasTarget = false;

	/** 到目标的二维距离 */
	UPROPERTY()
	float DistanceToTarget = MAX_flt;

	/** 上次请求寻路时的目标位置。追击任务用它判断玩家是否移动、是否需要重新规划路径。 */
	UPROPERTY()
	FVector LastRequestedTargetLocation = FVector::ZeroVector;

	/** 是否已经成功请求过一次路径 */
	UPROPERTY()
	bool bHasRequestedTarget = false;

};

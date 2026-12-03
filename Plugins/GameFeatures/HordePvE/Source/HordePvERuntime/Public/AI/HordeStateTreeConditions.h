// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassStateTreeTypes.h"

#include "HordeStateTreeConditions.generated.h"

struct FStateTreeExecutionContext;
struct FHordeTargetFragment;

namespace UE::MassBehavior
{
struct FStateTreeDependencyBuilder;
}

USTRUCT()
struct FHordeTargetDistanceConditionInstanceData
{
	GENERATED_BODY()

	/** 判定阈值（米）：距离 <= MaxDistance 视为满足 */
	UPROPERTY(EditAnywhere, Category = Parameter, meta = (ClampMin = "0.0"))
	float MaxDistance = 150.0f;

	/** 反向判定（用于“超出攻击范围”等过渡） */
	UPROPERTY(EditAnywhere, Category = Condition)
	bool bInvert = false;
};

/**
 * 检查 FHordeTargetFragment 是否有目标且距离满足阈值。
 * MaxDistance 设大（如 100000）时等价于“有目标”判断。
 */
USTRUCT(meta = (DisplayName = "Horde Target Distance"))
struct HORDEPVERUNTIME_API FHordeTargetDistanceCondition : public FMassStateTreeConditionBase
{
	GENERATED_BODY()

	using FInstanceDataType = FHordeTargetDistanceConditionInstanceData;

protected:
	virtual bool Link(FStateTreeLinker& Linker) override;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
	virtual void GetDependencies(UE::MassBehavior::FStateTreeDependencyBuilder& Builder) const override;

	TStateTreeExternalDataHandle<FHordeTargetFragment> TargetFragmentHandle;
};

// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassStateTreeTypes.h"
#include "Mass/HordeMassFragments.h"

#include "HordeStateTreeTasks.generated.h"

struct FStateTreeExecutionContext;
struct FHordeAIStateFragment;

namespace UE::MassBehavior
{
struct FStateTreeDependencyBuilder;
}

USTRUCT()
struct FHordeSetAIStateTaskInstanceData
{
	GENERATED_BODY()

	/** 进入该状态时要写入的动作状态 */
	UPROPERTY(EditAnywhere, Category = Parameter)
	EHordeAIActionState ActionState = EHordeAIActionState::Chase;
};

/**
 * 一次性任务：把 FHordeAIStateFragment.ActionState 写入指定枚举值。
 * 该碎片会被 MassHordeNetworkSyncProcessor 同步到客户端驱动动画/视觉。
 */
USTRUCT(meta = (DisplayName = "Horde Set AI State"))
struct HORDEPVERUNTIME_API FHordeSetAIStateTask : public FMassStateTreeTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FHordeSetAIStateTaskInstanceData;

protected:
	virtual bool Link(FStateTreeLinker& Linker) override;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void GetDependencies(UE::MassBehavior::FStateTreeDependencyBuilder& Builder) const override;

	TStateTreeExternalDataHandle<FHordeAIStateFragment> AIStateHandle;
};

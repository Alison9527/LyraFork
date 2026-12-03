// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/HordeStateTreeTasks.h"

#include "MassStateTreeDependency.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeStateTreeTasks)

bool FHordeSetAIStateTask::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(AIStateHandle);

	return true;
}

void FHordeSetAIStateTask::GetDependencies(UE::MassBehavior::FStateTreeDependencyBuilder& Builder) const
{
	Builder.AddReadWrite<FHordeAIStateFragment>();
}

EStateTreeRunStatus FHordeSetAIStateTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	FHordeAIStateFragment& AIState = Context.GetExternalData(AIStateHandle);

	AIState.ActionState = InstanceData.ActionState;

	return EStateTreeRunStatus::Succeeded;
}

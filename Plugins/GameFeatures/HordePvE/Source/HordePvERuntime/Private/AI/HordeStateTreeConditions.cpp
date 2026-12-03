// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/HordeStateTreeConditions.h"

#include "Mass/HordeMassAIFragments.h"
#include "MassStateTreeDependency.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeStateTreeConditions)

bool FHordeTargetDistanceCondition::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(TargetFragmentHandle);

	return true;
}

void FHordeTargetDistanceCondition::GetDependencies(UE::MassBehavior::FStateTreeDependencyBuilder& Builder) const
{
	Builder.AddReadOnly<FHordeTargetFragment>();
}

bool FHordeTargetDistanceCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FHordeTargetFragment& Target = Context.GetExternalData(TargetFragmentHandle);
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);

	const bool bResult = Target.bHasTarget && (Target.DistanceToTarget <= InstanceData.MaxDistance);
	return InstanceData.bInvert ? !bResult : bResult;
}

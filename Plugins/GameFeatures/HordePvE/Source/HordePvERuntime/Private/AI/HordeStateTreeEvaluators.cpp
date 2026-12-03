// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/HordeStateTreeEvaluators.h"

#include "AI/HordeAILog.h"
#include "AI/HordePlayerTargetSubsystem.h"
#include "Mass/HordeMassAIFragments.h"
#include "Mass/HordeMassFragments.h"
#include "MassCommonFragments.h"
#include "MassStateTreeDependency.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeStateTreeEvaluators)

bool FHordeFindNearestPlayerEvaluator::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(TransformHandle);
	Linker.LinkExternalData(PlayerTargetSubsystemHandle);
	Linker.LinkExternalData(TargetFragmentHandle);
	Linker.LinkExternalData(AIStateFragmentHandle);

	return true;
}

void FHordeFindNearestPlayerEvaluator::GetDependencies(UE::MassBehavior::FStateTreeDependencyBuilder& Builder) const
{
	Builder.AddReadOnly(TransformHandle);
	Builder.AddReadOnly(PlayerTargetSubsystemHandle);
	Builder.AddReadOnly<FHordeAIStateFragment>();
	Builder.AddReadWrite<FHordeTargetFragment>();
}

void FHordeFindNearestPlayerEvaluator::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	FHordeTargetFragment& Target = Context.GetExternalData(TargetFragmentHandle);

	// 死亡后必须清空目标，否则 Chase Task 每帧都会重新寻路并把 MoveTarget 写回 Move，
	// 覆盖掉同步处理器设置的 Stand，尸体会继续滑行。
	const FHordeAIStateFragment& AIState = Context.GetExternalData(AIStateFragmentHandle);
	if (AIState.ActionState == EHordeAIActionState::Dead)
	{
		InstanceData.bHasTarget = false;
		InstanceData.DistanceToTarget = MAX_flt;
		InstanceData.TargetLocation.Reset();
		Target.bHasTarget = false;
		Target.TargetLocation.Reset();
		Target.DistanceToTarget = MAX_flt;
		return;
	}

	InstanceData.TimeUntilRefresh -= DeltaTime;
	if (InstanceData.TimeUntilRefresh > 0.0f)
	{
		return;
	}
	InstanceData.TimeUntilRefresh = InstanceData.RefreshInterval;

	const UHordePlayerTargetSubsystem& PlayerTargets = Context.GetExternalData(PlayerTargetSubsystemHandle);
	const FTransformFragment& Transform = Context.GetExternalData(TransformHandle);

	const FVector EntityLocation = Transform.GetTransform().GetLocation();
	FVector PlayerLocation = FVector::ZeroVector;

	if (PlayerTargets.FindNearestPlayer(EntityLocation, InstanceData.MaxTargetDistance, PlayerLocation))
	{
		const bool bWasValid = InstanceData.bHasTarget;
		const FVector PreviousTargetLocation = Target.TargetLocation.EndOfPathPosition.IsSet()
			? Target.TargetLocation.EndOfPathPosition.GetValue()
			: FVector::ZeroVector;

		InstanceData.bHasTarget = true;
		InstanceData.TargetLocation.EndOfPathPosition = PlayerLocation;
		InstanceData.TargetLocation.EndOfPathIntent = EMassMovementAction::Move;
		InstanceData.DistanceToTarget = FVector::Dist2D(EntityLocation, PlayerLocation);

		Target.bHasTarget = true;
		Target.TargetLocation = InstanceData.TargetLocation;
		Target.DistanceToTarget = InstanceData.DistanceToTarget;

		if (!bWasValid)
		{
			UE_LOG(LogHordeAI, Log, TEXT("[FindNearestPlayer] Acquired target at %s, dist=%.0f"),
				*PlayerLocation.ToString(), InstanceData.DistanceToTarget);
		}
	}
	else
	{
		if (InstanceData.bHasTarget)
		{
			UE_LOG(LogHordeAI, Log, TEXT("[FindNearestPlayer] Lost target"));
		}

		InstanceData.bHasTarget = false;
		InstanceData.DistanceToTarget = MAX_flt;
		InstanceData.TargetLocation.Reset();

		Target.bHasTarget = false;
		Target.TargetLocation.Reset();
		Target.DistanceToTarget = MAX_flt;
	}
}

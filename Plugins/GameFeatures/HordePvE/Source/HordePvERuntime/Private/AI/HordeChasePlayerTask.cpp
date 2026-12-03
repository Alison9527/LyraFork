// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/HordeChasePlayerTask.h"

#include "AI/HordeAILog.h"
#include "Engine/World.h"
#include "Mass/HordeMassAIFragments.h"
#include "MassCommonFragments.h"
#include "MassMovementFragments.h"
#include "MassNavigationFragments.h"
#include "MassNavMeshNavigationFragments.h"
#include "MassStateTreeExecutionContext.h"
#include "NavCorridor.h"
#include "NavigationSystem.h"
#include "StateTreeLinker.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeChasePlayerTask)

bool FHordeChasePlayerTask::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(TransformHandle);
	Linker.LinkExternalData(MoveTargetHandle);
	Linker.LinkExternalData(AgentRadiusHandle);
	Linker.LinkExternalData(AgentHeightHandle);
	Linker.LinkExternalData(DesiredMovementHandle);
	Linker.LinkExternalData(MovementParamsHandle);
	Linker.LinkExternalData(CachedPathHandle);
	Linker.LinkExternalData(ShortPathHandle);
	Linker.LinkExternalData(TargetFragmentHandle);

	return true;
}

bool FHordeChasePlayerTask::RequestPath(FStateTreeExecutionContext& Context, const FVector& TargetPosition) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	FMassStateTreeExecutionContext& MassContext = static_cast<FMassStateTreeExecutionContext&>(Context);

	UWorld* World = Context.GetWorld();
	UNavigationSystemV1* NavSys = World ? Cast<UNavigationSystemV1>(World->GetNavigationSystem()) : nullptr;
	if (!NavSys)
	{
		UE_LOG(LogHordeAI, Warning, TEXT("[Chase] Missing navigation system."));
		return false;
	}

	const FVector AgentNavLocation = Context.GetExternalData(TransformHandle).GetTransform().GetLocation();
	const FAgentRadiusFragment& AgentRadius = Context.GetExternalData(AgentRadiusHandle);
	const FAgentHeightFragment& AgentHeight = Context.GetExternalData(AgentHeightHandle);
	const FNavAgentProperties NavAgentProperties(AgentRadius.Radius, AgentHeight.Height);

	const ANavigationData* NavData = NavSys->GetNavDataForProps(NavAgentProperties, AgentNavLocation);
	if (!NavData)
	{
		UE_LOG(LogHordeAI, Warning, TEXT("[Chase] Invalid NavData at %s"), *AgentNavLocation.ToCompactString());
		return false;
	}

	FPathFindingQuery Query(NavSys, *NavData, AgentNavLocation, TargetPosition);
	if (!Query.NavData.IsValid())
	{
		Query.NavData = NavSys->GetNavDataForProps(NavAgentProperties, Query.StartLocation);
	}

	FPathFindingResult Result(ENavigationQueryResult::Error);
	if (Query.NavData.IsValid())
	{
		Result = Query.NavData->FindPath(NavAgentProperties, Query);
	}

	if (!Result.IsSuccessful() || !Result.Path.IsValid())
	{
		UE_LOG(LogHordeAI, Verbose, TEXT("[Chase] Failed to find path to %s"), *TargetPosition.ToCompactString());
		return false;
	}

	Result.Path->RemoveOverlappingPoints(FNavCorridor::OverlappingPointTolerance);

	// 单点路径说明已经在目标附近，无需启动新的移动动作。
	if (Result.Path->GetPathPoints().Num() <= 1)
	{
		return true;
	}

	FMassNavMeshCachedPathFragment& CachedPath = Context.GetExternalData(CachedPathHandle);
	CachedPath.NavPath = Result.Path;
	CachedPath.PathSource = EMassNavigationPathSource::NavMesh;
	CachedPath.Corridor = MakeShared<FNavCorridor>();

	const FSharedConstNavQueryFilter NavQueryFilter =
		Query.QueryFilter ? Query.QueryFilter : NavData->GetDefaultQueryFilter();

	FNavCorridorParams CorridorParams;
	CorridorParams.SetFromWidth(InstanceData.CorridorWidth);
	CorridorParams.PathOffsetFromBoundaries = InstanceData.OffsetFromBoundaries;
	CachedPath.Corridor->BuildFromPath(*CachedPath.NavPath, NavQueryFilter, CorridorParams);

	FMassNavMeshShortPathFragment& ShortPath = Context.GetExternalData(ShortPathHandle);
	ShortPath.RequestShortPath(CachedPath.Corridor, /*StartIndex*/ 0, /*NumLeadingPoints*/ 0, InstanceData.EndDistanceThreshold);
	CachedPath.NavPathNextStartIndex = static_cast<uint16>(FMath::Max(
		ShortPath.NumPoints - FMassNavMeshShortPathFragment::NumPointsBeyondUpdate - FMassNavMeshCachedPathFragment::NumLeadingPoints, 0));

	FMassMoveTargetFragment& MoveTarget = Context.GetExternalData(MoveTargetHandle);
	const FMassMovementParameters& MovementParams = Context.GetExternalData(MovementParamsHandle);
	float DesiredSpeed = FMath::Min(
		MovementParams.GenerateDesiredSpeed(InstanceData.MovementStyle, MassContext.GetEntity().Index) * InstanceData.SpeedScale,
		MovementParams.MaxSpeed);

	const FMassDesiredMovementFragment& DesiredMovement = Context.GetExternalData(DesiredMovementHandle);
	DesiredSpeed = FMath::Min(DesiredSpeed, DesiredMovement.DesiredMaxSpeedOverride);

	MoveTarget.DesiredSpeed.Set(DesiredSpeed);
	MoveTarget.CreateNewAction(EMassMovementAction::Move, *World);

	return true;
}

bool FHordeChasePlayerTask::UpdateShortPath(FStateTreeExecutionContext& Context) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	FMassNavMeshCachedPathFragment& CachedPath = Context.GetExternalData(CachedPathHandle);
	FMassNavMeshShortPathFragment& ShortPath = Context.GetExternalData(ShortPathHandle);

	ShortPath.RequestShortPath(CachedPath.Corridor, CachedPath.NavPathNextStartIndex,
		FMassNavMeshCachedPathFragment::NumLeadingPoints, InstanceData.EndDistanceThreshold);

	CachedPath.NavPathNextStartIndex += static_cast<uint16>(FMath::Max(
		ShortPath.NumPoints - FMassNavMeshShortPathFragment::NumPointsBeyondUpdate - FMassNavMeshCachedPathFragment::NumLeadingPoints, 0));

	return true;
}

EStateTreeRunStatus FHordeChasePlayerTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FHordeTargetFragment& Target = Context.GetExternalData(TargetFragmentHandle);
	Target.bHasRequestedTarget = false;
	Target.LastRequestedTargetLocation = FVector::ZeroVector;

	if (!Target.bHasTarget || !Target.TargetLocation.EndOfPathPosition.IsSet())
	{
		// Evaluator 还没给出目标，保持 Running，下一帧 Tick 会补上。
		return EStateTreeRunStatus::Running;
	}

	const FVector Goal = Target.TargetLocation.EndOfPathPosition.GetValue();
	if (RequestPath(Context, Goal))
	{
		Target.LastRequestedTargetLocation = Goal;
		Target.bHasRequestedTarget = true;
		UE_LOG(LogHordeAI, Log, TEXT("[Chase] Enter, initial path to %s"), *Goal.ToCompactString());
	}
	else
	{
		Target.bHasRequestedTarget = false;
	}

	// 永不返回 Succeeded / Failed：状态不会自然完成。
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FHordeChasePlayerTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	FHordeTargetFragment& Target = Context.GetExternalData(TargetFragmentHandle);
	FMassNavMeshShortPathFragment& ShortPath = Context.GetExternalData(ShortPathHandle);

	if (!Target.bHasTarget || !Target.TargetLocation.EndOfPathPosition.IsSet())
	{
		// 目标丢失时停止旧路径，避免继续追逐过期目标。
		FMassMoveTargetFragment& MoveTarget = Context.GetExternalData(MoveTargetHandle);
		if (MoveTarget.GetCurrentAction() != EMassMovementAction::Stand)
		{
			MoveTarget.CreateNewAction(EMassMovementAction::Stand, *Context.GetWorld());
		}
		Target.bHasRequestedTarget = false;
		return EStateTreeRunStatus::Running;
	}

	const FVector Goal = Target.TargetLocation.EndOfPathPosition.GetValue();
	const bool bTargetMoved = !Target.bHasRequestedTarget
		|| FVector::Dist2D(Goal, Target.LastRequestedTargetLocation) > InstanceData.RepathDistanceThreshold;

	if (bTargetMoved)
	{
		if (RequestPath(Context, Goal))
		{
			Target.LastRequestedTargetLocation = Goal;
			Target.bHasRequestedTarget = true;
			UE_LOG(LogHordeAI, Verbose, TEXT("[Chase] Repath to %s"), *Goal.ToCompactString());
		}
		else
		{
			Target.bHasRequestedTarget = false;
		}
		return EStateTreeRunStatus::Running;
	}

	// 目标未变但短路径是分段结果，继续沿缓存走廊推进。
	if (ShortPath.IsDone() && ShortPath.bPartialResult)
	{
		UpdateShortPath(Context);
	}
	else if (ShortPath.IsDone())
	{
		// 完整路径走完（通常玩家没动或到达目标），允许下一 Tick 重试。
		Target.bHasRequestedTarget = false;
	}

	// 关键：追击是持续行为，状态永不完成。
	// 引擎 NavMesh Path Follow 在这里返回 Succeeded，一旦状态上挂了
	// On State Completed → Idle 就会切进 NavMesh Stand，移动系统归零。
	return EStateTreeRunStatus::Running;
}

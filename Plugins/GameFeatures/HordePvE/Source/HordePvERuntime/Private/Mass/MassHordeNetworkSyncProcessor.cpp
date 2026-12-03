// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/MassHordeNetworkSyncProcessor.h"

#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Mass/EntityFragments.h"
#include "Mass/HordeMassAIFragments.h"
#include "Mass/HordeMassFragments.h"
#include "MassCommandBuffer.h"
#include "MassExecutionContext.h"
#include "Mass/MassReplicationManager.h"
#include "MassCommonTypes.h"
#include "MassMovementFragments.h"
#include "MassNavigationFragments.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassHordeNetworkSyncProcessor)

DEFINE_LOG_CATEGORY_STATIC(LogHordeNetSync, Log, All);

namespace
{
	// 换成怪物模型后默认关闭红球/黄线，避免和模型重叠。
	// 需要排查位置时控制台输入 horde.Debug.DrawSyncVisuals 1 即可重新打开。
	static TAutoConsoleVariable<int32> CVarHordeDrawDebugVisuals(
		TEXT("horde.Debug.DrawSyncVisuals"),
		0,
		TEXT("Draw debug spheres/lines for replicated Mass entities. 0=off (default), 1=on."),
		ECVF_Default);
}

UMassHordeNetworkSyncProcessor::UMassHordeNetworkSyncProcessor()
	: EntityQuery(*this)
{
	// 同步只在服务端进行；Standalone 用于单人/PIE 调试
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);
	bRequiresGameThreadExecution = true;

	// 放在移动处理之后，保证读取的是本帧最终位置
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::Movement);
}

void UMassHordeNetworkSyncProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FHordeNetworkIDFragment>(EMassFragmentAccess::ReadWrite);
	// 伤害回写 Health / ActionState=Dead，以及死亡时停止移动，都需要写权限。
	EntityQuery.AddRequirement<FHordeAIStateFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FHordeTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassVelocityFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassMoveTargetFragment>(EMassFragmentAccess::ReadWrite);
}

void UMassHordeNetworkSyncProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = Context.GetWorld();
	if (!World)
	{
		return;
	}

	AMassReplicationManager* Manager = AMassReplicationManager::Get(World);
	if (!Manager)
	{
		return;
	}

	// 一次性收集玩家位置，避免遍历每个实体时重复迭代 PlayerController
	TArray<FVector> PlayerLocations;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get())
		{
			if (APawn* Pawn = PC->GetPawn())
			{
				PlayerLocations.Add(Pawn->GetActorLocation());
			}
		}
	}

	const AGameStateBase* GameState = World->GetGameState();
	const float ServerNow = GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : World->GetTimeSeconds();

	// 调试期（只生成 1 个怪物）提高采样频率，让位置与朝向更连贯。
	// 正式上量时按带宽调回 30 / 15 / 3 Hz，并把 Near 阈值调回 800cm。
	constexpr float NearDistSq = 1200.0f * 1200.0f;
	constexpr float MidDistSq = 3500.0f * 3500.0f;
	constexpr float NearInterval = 1.0f / 30.0f;
	constexpr float MidInterval = 1.0f / 20.0f;
	constexpr float FarInterval = 1.0f / 10.0f;

	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& LocalContext)
	{
		TArrayView<FHordeNetworkIDFragment> NetFragments = LocalContext.GetMutableFragmentView<FHordeNetworkIDFragment>();
		TArrayView<FHordeAIStateFragment> AIStates = LocalContext.GetMutableFragmentView<FHordeAIStateFragment>();
		TConstArrayView<FTransformFragment> Transforms = LocalContext.GetFragmentView<FTransformFragment>();
		TConstArrayView<FHordeTargetFragment> Targets = LocalContext.GetFragmentView<FHordeTargetFragment>();
		TArrayView<FMassVelocityFragment> Velocities = LocalContext.GetMutableFragmentView<FMassVelocityFragment>();
		TArrayView<FMassMoveTargetFragment> MoveTargets = LocalContext.GetMutableFragmentView<FMassMoveTargetFragment>();

		for (int32 Index = 0; Index < NetFragments.Num(); ++Index)
		{
			FHordeNetworkIDFragment& Net = NetFragments[Index];
			FHordeAIStateFragment& AI = AIStates[Index];
			const FVector Position = Transforms[Index].GetTransform().GetLocation();
			const float Yaw = Transforms[Index].GetTransform().Rotator().Yaw;
			const FHordeTargetFragment& Target = Targets[Index];
			FMassVelocityFragment& Velocity = Velocities[Index];
			FMassMoveTargetFragment& MoveTarget = MoveTargets[Index];
			const float Speed = Velocity.Value.Size();

			//--------------------------------------------------------------
			// 1. 消费 Lyra 伤害：DamageProxy 的 HealthComponent 回调只上报数值，
			//    真正的 Fragment 写入必须在 Mass 的执行上下文里做。
			//--------------------------------------------------------------
			float NewHealth = 0.0f;
			float NewMaxHealth = 0.0f;
			if (Manager->ConsumeDamage(Net.NetID, NewHealth, NewMaxHealth))
			{
				if (NewMaxHealth > 0.0f)
				{
					AI.MaxHealth = NewMaxHealth;
				}
				AI.Health = FMath::Max(0.0f, NewHealth);
				Net.bForceImmediateSync = true;

				if (AI.Health <= 0.0f && AI.ActionState != EHordeAIActionState::Dead)
				{
					AI.ActionState = EHordeAIActionState::Dead;
					AI.DeathTime = ServerNow;
					UE_LOG(LogHordeNetSync, Log, TEXT("NetID=%d killed by Lyra damage"), Net.NetID);
				}
			}

			//--------------------------------------------------------------
			// 2. 死亡：停止移动、立刻同步 Dead，延迟到尸体时间结束再销毁 Entity。
			//--------------------------------------------------------------
			if (AI.ActionState == EHordeAIActionState::Dead)
			{
				Velocity.Value = FVector::ZeroVector;
				if (MoveTarget.GetCurrentAction() != EMassMovementAction::Stand)
				{
					MoveTarget.CreateNewAction(EMassMovementAction::Stand, *World);
				}
				if (AI.DeathTime <= 0.0f)
				{
					AI.DeathTime = ServerNow;
				}

				if (ServerNow - AI.DeathTime >= Manager->GetCorpseLifetime())
				{
					Manager->UnregisterServerEntity(Net.NetID);
					LocalContext.Defer().DestroyEntity(LocalContext.GetEntity(Index));
					continue;
				}

				Manager->UpdateServerEntity(Net.NetID, Position, Yaw, AI.ActionState, 0.0f);
				Net.LastSyncTime = ServerNow;
				Net.LastSyncedActionState = AI.ActionState;
				Net.bForceImmediateSync = false;
				continue;
			}

			// 服务端伤害代理每帧跟随 Entity（bReplicateMovement=false，无网络开销）。
			Manager->UpdateDamageProxyTransform(Net.NetID, Position, Yaw);

			// 最近玩家距离决定同步频率
			float MinDistSq = TNumericLimits<float>::Max();
			FVector NearestPlayer = FVector::ZeroVector;
			bool bHasPlayer = false;
			for (const FVector& PlayerLoc : PlayerLocations)
			{
				const float DistSq = FVector::DistSquared2D(Position, PlayerLoc);
				if (DistSq < MinDistSq)
				{
					MinDistSq = DistSq;
					NearestPlayer = PlayerLoc;
					bHasPlayer = true;
				}
			}

			EHordeNetLOD LOD = EHordeNetLOD::Far;
			float Interval = FarInterval;
			if (MinDistSq <= NearDistSq)
			{
				LOD = EHordeNetLOD::Near;
				Interval = NearInterval;
			}
			else if (MinDistSq <= MidDistSq)
			{
				LOD = EHordeNetLOD::Mid;
				Interval = MidInterval;
			}

			// 首次出现必须注册
			if (Net.NetID == 0)
			{
				Net.NetID = Manager->RegisterServerEntity(AI.EnemyType, Position, Yaw, AI.MaxHealth);
				Net.LastSyncTime = ServerNow;
				Net.LastSyncedActionState = AI.ActionState;
				UE_LOG(LogHordeNetSync, Verbose, TEXT("Registered Mass entity NetID=%d Type=%d"), Net.NetID, static_cast<int32>(AI.EnemyType));

				// 调试：注册瞬间画一个红球标记出生点
				if (CVarHordeDrawDebugVisuals.GetValueOnGameThread() != 0)
				{
					DrawDebugSphere(World, Position, 45.0f, 8, FColor::Red, false, 1.0f);
				}
				continue;
			}

			// 关键状态突变直通车：无视 LOD 间隔立即同步
			const bool bCriticalState = AI.ActionState == EHordeAIActionState::AttackWindup
				|| AI.ActionState == EHordeAIActionState::Stunned
				|| AI.ActionState == EHordeAIActionState::Dead;
			const bool bStateJustChanged = Net.LastSyncedActionState != AI.ActionState;
			const bool bImmediate = Net.bForceImmediateSync || (bCriticalState && bStateJustChanged);

			if (!bImmediate && ServerNow - Net.LastSyncTime < Interval)
			{
				continue; // 未到 LOD 频率，不要 MarkItemDirty
			}

			const float HealthRatio = AI.MaxHealth > 0.0f ? AI.Health / AI.MaxHealth : 1.0f;
			Manager->UpdateServerEntity(Net.NetID, Position, Yaw, AI.ActionState, HealthRatio);

			Net.LastSyncTime = ServerNow;
			Net.LastSyncedActionState = AI.ActionState;
			Net.NetLOD = LOD;
			Net.bForceImmediateSync = false;

			// 调试可视化：红球=实体位置，黄线=实体到最近玩家
			if (CVarHordeDrawDebugVisuals.GetValueOnGameThread() != 0)
			{
				DrawDebugSphere(World, Position, 45.0f, 8, FColor::Red, false, Interval);
				if (bHasPlayer)
				{
					DrawDebugLine(World, Position, NearestPlayer, FColor::Yellow, false, Interval, 0, 2.0f);
				}
			}

			UE_LOG(LogHordeNetSync, Log, TEXT("NetID=%d Pos=%s Action=%d PlayerDist=%.0f HasTarget=%d Speed=%.0f MoveSpd=%.0f MoveAction=%s ActionID=%d MoveStart=%.1f DistToGoal=%.0f"),
				Net.NetID, *Position.ToString(), static_cast<int32>(AI.ActionState),
				bHasPlayer ? FMath::Sqrt(MinDistSq) : -1.0f,
				Target.bHasTarget ? 1 : 0, Speed,
				MoveTarget.DesiredSpeed.Get(),
				*UEnum::GetValueAsString(MoveTarget.GetCurrentAction()),
				MoveTarget.GetCurrentActionID(),
				MoveTarget.GetCurrentActionStartTime(), MoveTarget.DistanceToGoal);
		}
	});
}

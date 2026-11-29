// Copyright Epic Games, Inc. All Rights Reserved.

#include "Horde/HordePlayerSpawningManagerComponent.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Horde/HordeGameplayTags.h"
#include "Player/LyraPlayerStart.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordePlayerSpawningManagerComponent)

DEFINE_LOG_CATEGORY_STATIC(LogHordeSpawning, Log, All);

UHordePlayerSpawningManagerComponent::UHordePlayerSpawningManagerComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

AActor* UHordePlayerSpawningManagerComponent::OnChoosePlayerStart(AController* Player, TArray<ALyraPlayerStart*>& PlayerStarts)
{
	if (!Player || PlayerStarts.IsEmpty())
	{
		return nullptr;
	}

	// 收集中途仍存活的队友位置（Player 自己此时还没有 Pawn）
	TArray<FVector> AliveTeammateLocations;
	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* OtherController = It->Get();
			if (!OtherController || OtherController == Player)
			{
				continue;
			}

			if (APawn* OtherPawn = OtherController->GetPawn())
			{
				AliveTeammateLocations.Add(OtherPawn->GetActorLocation());
			}
		}
	}

	// 队友几何重心
	FVector SquadCentroid = FVector::ZeroVector;
	for (const FVector& Location : AliveTeammateLocations)
	{
		SquadCentroid += Location;
	}
	if (!AliveTeammateLocations.IsEmpty())
	{
		SquadCentroid /= static_cast<float>(AliveTeammateLocations.Num());
	}

	ALyraPlayerStart* BestStart = nullptr;
	float BestScore = -MAX_flt;

	for (ALyraPlayerStart* Start : PlayerStarts)
	{
		if (!Start || Start->IsClaimed())
		{
			continue;
		}

		float Score = 0.0f;
		if (AliveTeammateLocations.IsEmpty())
		{
			// 开局：优先带 Horde.Spawn.Initial 的出生点，把 5 人集中在安全区。
			// 同时兼容关卡里手填的 Actor Tag，方便不用编译就能调。
			const bool bIsInitial = Start->GetGameplayTags().HasTag(HordeGameplayTags::Spawn_Initial)
				|| Start->ActorHasTag(FName(TEXT("Spawn.Initial")));
			Score = bIsInitial ? 100.0f : 10.0f;
		}
		else
		{
			// 战中复活：围绕队友重心，距离理想值时得分最高
			const float DistToCentroid = FVector::Dist(Start->GetActorLocation(), SquadCentroid);
			Score = 1000.0f - FMath::Abs(DistToCentroid - IdealSquadDistance);

			if (DistToCentroid < MinSquadDistance || DistToCentroid > MaxSquadDistance)
			{
				Score -= 200.0f;
			}
		}

		if (Score > BestScore)
		{
			BestScore = Score;
			BestStart = Start;
		}
	}

	if (BestStart)
	{
		// 立即认领，防止同一帧内后续玩家的 IsClaimed() 还没看到占用而重叠生成。
		// 基类 ChoosePlayerStart 之后还会再 TryClaim 一次，重复调用是安全的（返回 false）。
		BestStart->TryClaim(Player);
		UE_LOG(LogHordeSpawning, Log, TEXT("Picked PlayerStart %s (score=%.1f) for %s"),
			*BestStart->GetName(), BestScore, *Player->GetName());
		return BestStart;
	}

	return Super::OnChoosePlayerStart(Player, PlayerStarts);
}

// Copyright Epic Games, Inc. All Rights Reserved.

#include "Player/HordePlayerSpawningManagerComponent.h"

#include "Character/LyraHealthComponent.h"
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
	if (!Player || PlayerStarts.IsEmpty() || !GetWorld())
	{
		return nullptr;
	}

	// 只统计仍存活的队友（Player 自己此刻还没有 Pawn）
	TArray<FVector> AliveTeammateLocations;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* OtherController = It->Get();
		if (!OtherController || OtherController == Player)
		{
			continue;
		}

		APawn* OtherPawn = OtherController->GetPawn();
		if (!OtherPawn)
		{
			continue;
		}

		if (const ULyraHealthComponent* HealthComp = ULyraHealthComponent::FindHealthComponent(OtherPawn))
		{
			if (HealthComp->IsDeadOrDying())
			{
				continue;
			}
		}

		AliveTeammateLocations.Add(OtherPawn->GetActorLocation());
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

		const bool bHasInitialTag = Start->GetGameplayTags().HasTag(HordeGameplayTags::Spawn_Initial);
		float Score = 0.0f;

		if (AliveTeammateLocations.IsEmpty())
		{
			// 开局集结：优先带 Horde.Spawn.Initial 的安全出生点
			Score = bHasInitialTag ? 1000.0f : 10.0f;
		}
		else
		{
			// 战中复活：越靠近理想距离分越高，过近/过远额外扣分
			const float DistToCentroid = FVector::Dist(Start->GetActorLocation(), SquadCentroid);
			Score = 1000.0f - FMath::Abs(DistToCentroid - IdealSquadRespawnDistance);

			if (DistToCentroid < MinSquadDistance || DistToCentroid > MaxSquadDistance)
			{
				Score -= 200.0f;
			}

			if (bHasInitialTag)
			{
				Score -= InitialStartPenalty;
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
		// 立即认领，防止同帧内后续玩家还没看到占用而重叠生成。
		// 基类 ChoosePlayerStart 之后还会 TryClaim 一次；重复调用安全返回 false。
		BestStart->TryClaim(Player);
		UE_LOG(LogHordeSpawning, Log, TEXT("Picked PlayerStart %s (score=%.1f) for %s"),
			*BestStart->GetName(), BestScore, *Player->GetName());
		return BestStart;
	}

	return Super::OnChoosePlayerStart(Player, PlayerStarts);
}

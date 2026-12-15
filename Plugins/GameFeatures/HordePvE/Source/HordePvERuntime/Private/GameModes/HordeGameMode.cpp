// Copyright Epic Games, Inc. All Rights Reserved.

#include "GameModes/HordeGameMode.h"

#include "Character/LyraHealthComponent.h"
#include "GameModes/HordeGameState.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Player/LyraPlayerState.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeGameMode)

AHordeGameMode::AHordeGameMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// ALyraGameMode 构造函数里也是这么设置的；这里改成我们的 GameState，
	// 由它自带 UHordePlayerSpawningManagerComponent，无需 Experience 额外挂组件。
	GameStateClass = AHordeGameState::StaticClass();
}

void AHordeGameMode::GenericPlayerInitialization(AController* NewPlayer)
{
	// This experience has no team creation component. Lyra requires a team on the
	// shooter before it can damage an unaffiliated target with an ability system.
	if (APlayerController* PC = Cast<APlayerController>(NewPlayer))
	{
		ALyraPlayerState* State = PC->GetPlayerState<ALyraPlayerState>();
		if (State && !State->IsOnlyASpectator() && State->GetGenericTeamId() == FGenericTeamId::NoTeam)
		{
			State->SetGenericTeamId(FGenericTeamId(0));
		}
	}
	Super::GenericPlayerInitialization(NewPlayer);
}

void AHordeGameMode::RespawnAllDeadPlayers()
{
	if (!HasAuthority() || !GetWorld())
	{
		return;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || PC->IsPendingKillPending())
		{
			continue;
		}

		bool bNeedsRespawn = false;
		if (APawn* CurrentPawn = PC->GetPawn())
		{
			if (const ULyraHealthComponent* HealthComp = ULyraHealthComponent::FindHealthComponent(CurrentPawn))
			{
				bNeedsRespawn = HealthComp->IsDeadOrDying();
			}
			else if (CurrentPawn->IsHidden() || CurrentPawn->GetLifeSpan() > 0.0f)
			{
				// 没有 HealthComponent 但已经是尸体表现：按阵亡处理
				bNeedsRespawn = true;
			}
		}
		else
		{
			// Pawn 已销毁（观战状态）
			bNeedsRespawn = true;
		}

		if (!bNeedsRespawn)
		{
			continue;
		}

		if (APawn* OldPawn = PC->GetPawn())
		{
			PC->UnPossess();
			OldPawn->Destroy();
		}

		// RestartPlayer -> ChoosePlayerStart -> HordeGameState 上的出生组件评分
		RestartPlayer(PC);
	}
}

int32 AHordeGameMode::GetAlivePlayerCount() const
{
	int32 AliveCount = 0;
	if (!GetWorld())
	{
		return 0;
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!PC || PC->IsPendingKillPending())
		{
			continue;
		}

		const APawn* Pawn = PC->GetPawn();
		if (!Pawn)
		{
			continue;
		}

		if (const ULyraHealthComponent* HealthComp = ULyraHealthComponent::FindHealthComponent(Pawn))
		{
			if (!HealthComp->IsDeadOrDying())
			{
				++AliveCount;
			}
		}
		else
		{
			++AliveCount;
		}
	}

	return AliveCount;
}

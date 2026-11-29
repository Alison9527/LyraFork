// Copyright Epic Games, Inc. All Rights Reserved.

#include "Horde/HordeGamePhaseComponent.h"

#include "AbilitySystemComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeGamePhaseComponent)

DEFINE_LOG_CATEGORY_STATIC(LogHordePhase, Log, All);

UHordeGamePhaseComponent::UHordeGamePhaseComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsReplicatedByDefault(true);

	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bAllowTickOnDedicatedServer = true;

	WaveDurations = { 60.0f, 75.0f, 90.0f };
}

void UHordeGamePhaseComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetOwnerRole() != ROLE_Authority)
	{
		// 客户端只依赖复制下来的 PhaseEndServerTime 本地求差，不需要 Tick
		return;
	}

	SetComponentTickEnabled(true);
	TransitionToPhase(EHordeGamePhase::WaitingForPlayers);
}

void UHordeGamePhaseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	const double ServerNow = GameState->GetServerWorldTimeSeconds();

	switch (CurrentPhase)
	{
	case EHordeGamePhase::WaitingForPlayers:
		// 满员立即开局，否则等超时强制开局（避免死等机器人）
		if (GameState->PlayerArray.Num() >= RequiredPlayers || ServerNow >= PhaseEndServerTime)
		{
			TransitionToPhase(EHordeGamePhase::Warmup);
		}
		break;

	case EHordeGamePhase::Warmup:
		if (ServerNow >= PhaseEndServerTime)
		{
			CurrentWaveIndex = 1;
			TransitionToPhase(EHordeGamePhase::WaveActive);
		}
		break;

	case EHordeGamePhase::WaveActive:
		if (ServerNow >= PhaseEndServerTime)
		{
			TransitionToPhase(CurrentWaveIndex < WaveDurations.Num()
				? EHordeGamePhase::Intermission
				: EHordeGamePhase::Extraction);
		}
		break;

	case EHordeGamePhase::Intermission:
		if (ServerNow >= PhaseEndServerTime)
		{
			++CurrentWaveIndex;
			TransitionToPhase(EHordeGamePhase::WaveActive);
		}
		break;

	case EHordeGamePhase::Extraction:
		HandleExtractionTick(DeltaTime);
		if (ServerNow >= PhaseEndServerTime)
		{
			// 超时仍未上传完成，按失败结算
			TransitionToPhase(EHordeGamePhase::GameOver);
		}
		break;

	case EHordeGamePhase::GameOver:
		if (ServerNow >= PhaseEndServerTime)
		{
			GetWorld()->ServerTravel(TEXT("?restart"));
		}
		break;
	}
}

void UHordeGamePhaseComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UHordeGamePhaseComponent, CurrentPhase);
	DOREPLIFETIME(UHordeGamePhaseComponent, CurrentWaveIndex);
	DOREPLIFETIME(UHordeGamePhaseComponent, PhaseEndServerTime);
	DOREPLIFETIME(UHordeGamePhaseComponent, ExtractionProgress);
}

float UHordeGamePhaseComponent::GetRemainingPhaseTime() const
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!GameState)
	{
		return 0.0f;
	}

	return FMath::Max(0.0f, PhaseEndServerTime - static_cast<float>(GameState->GetServerWorldTimeSeconds()));
}

void UHordeGamePhaseComponent::SetPhaseEndTime(float DurationSeconds)
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const double ServerNow = GameState ? GameState->GetServerWorldTimeSeconds() : 0.0;
	PhaseEndServerTime = static_cast<float>(ServerNow + FMath::Max(0.0f, DurationSeconds));
}

void UHordeGamePhaseComponent::TransitionToPhase(EHordeGamePhase NewPhase)
{
	if (CurrentPhase == NewPhase)
	{
		return;
	}

	const EHordeGamePhase OldPhase = CurrentPhase;
	CurrentPhase = NewPhase;

	switch (NewPhase)
	{
	case EHordeGamePhase::WaitingForPlayers:
		SetPhaseEndTime(WaitingForPlayersTimeout);
		break;

	case EHordeGamePhase::Warmup:
		SetPhaseEndTime(WarmupDuration);
		break;

	case EHordeGamePhase::WaveActive:
	{
		const int32 DurationIndex = FMath::Clamp(CurrentWaveIndex - 1, 0, WaveDurations.Num() - 1);
		const float Duration = WaveDurations.IsEmpty() ? 60.0f : WaveDurations[DurationIndex];
		SetPhaseEndTime(Duration);
		break;
	}

	case EHordeGamePhase::Intermission:
		SetPhaseEndTime(IntermissionDuration);
		HandleIntermissionStart();
		break;

	case EHordeGamePhase::Extraction:
		SetPhaseEndTime(ExtractionTimeout);
		ExtractionProgress = 0.0f;
		break;

	case EHordeGamePhase::GameOver:
		SetPhaseEndTime(GameOverDuration);
		break;
	}

	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}

	UE_LOG(LogHordePhase, Log, TEXT("Phase: %d -> %d, Wave=%d, EndServerTime=%.2f"),
		static_cast<int32>(OldPhase), static_cast<int32>(NewPhase), CurrentWaveIndex, PhaseEndServerTime);

	// 服务端不会收到自己的 OnRep，手动触发一次以保证两边都能广播
	OnRep_CurrentPhase(OldPhase);
}

void UHordeGamePhaseComponent::HandleIntermissionStart()
{
	UWorld* World = GetWorld();
	AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
	AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameMode || !GameState)
	{
		return;
	}

	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		APlayerController* PlayerController = Cast<APlayerController>(PlayerState ? PlayerState->GetOwner() : nullptr);
		if (!PlayerController)
		{
			continue;
		}

		// Lyra 的死亡 Pawn 会被销毁/解除持有，GetPawn() == nullptr 即视为阵亡
		if (PlayerController->GetPawn() == nullptr)
		{
			GameMode->RestartPlayer(PlayerController);
		}

		RefillAmmoForPlayer(PlayerController);
	}
}

void UHordeGamePhaseComponent::RefillAmmoForPlayer(AController* Player)
{
	if (!Player || !AmmoRefillEffect)
	{
		return;
	}

	APawn* Pawn = Player->GetPawn();
	UAbilitySystemComponent* ASC = Pawn ? Pawn->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!ASC)
	{
		return;
	}

	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(Pawn);
	const FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(AmmoRefillEffect, 1.0f, Context);
	if (Spec.IsValid())
	{
		ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
}

void UHordeGamePhaseComponent::HandleExtractionTick(float DeltaTime)
{
	AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	int32 AliveInZone = 0;
	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		AController* Controller = Cast<AController>(PlayerState ? PlayerState->GetOwner() : nullptr);
		APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		if (!Pawn)
		{
			continue;
		}

		if (FVector::Dist2D(Pawn->GetActorLocation(), ExtractionCenter) <= ExtractionRadius)
		{
			++AliveInZone;
		}
	}

	if (AliveInZone <= 0)
	{
		return;
	}

	ExtractionProgress += (DeltaTime / FMath::Max(0.01f, ExtractionDuration))
		* (1.0f + 0.15f * static_cast<float>(AliveInZone - 1));
	ExtractionProgress = FMath::Clamp(ExtractionProgress, 0.0f, 1.0f);

	if (ExtractionProgress >= 1.0f)
	{
		TransitionToPhase(EHordeGamePhase::GameOver);
	}
}

void UHordeGamePhaseComponent::OnRep_CurrentPhase(EHordeGamePhase OldPhase)
{
	OnPhaseChanged.Broadcast(CurrentPhase, OldPhase);
}

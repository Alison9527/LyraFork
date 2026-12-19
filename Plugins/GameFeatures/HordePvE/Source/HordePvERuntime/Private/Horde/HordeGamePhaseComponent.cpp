// Copyright Epic Games, Inc. All Rights Reserved.

#include "Horde/HordeGamePhaseComponent.h"

#include "AbilitySystemComponent.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameModes/HordeGameMode.h"
#include "Character/LyraHealthComponent.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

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

	// The Horde experience doesn't include the full Shooter HUD. Use its
	// existing health widget, which binds to possession and Lyra health changes.
	static ConstructorHelpers::FClassFinder<UUserWidget> HealthBar(TEXT("/Game/UI/Hud/W_Healthbar"));
	HealthBarClass = HealthBar.Class;
}

void UHordeGamePhaseComponent::BeginPlay()
{
	Super::BeginPlay();

	// 客户端也要开 Tick：虽然不跑状态机，但要用复制下来的 PhaseEndServerTime
	// 本地求差并每帧把阶段与时间打印到屏幕。
	SetComponentTickEnabled(true);

	if (GetOwnerRole() == ROLE_Authority)
	{
		const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
		UE_LOG(LogHordePhase, Warning,
			TEXT("PhaseComponent BeginPlay on AUTHORITY. Players=%d Required=%d NetMode=%d"),
			GameState ? GameState->PlayerArray.Num() : -1, RequiredPlayers,
			static_cast<int32>(GetNetMode()));

		// CurrentPhase already defaults to WaitingForPlayers, so TransitionToPhase
		// would return without setting a deadline. Skip matchmaking in solo PIE.
		if (GetNetMode() == NM_Standalone)
		{
			TransitionToPhase(EHordeGamePhase::Warmup);
		}
		else
		{
			SetPhaseEndTime(WaitingForPlayersTimeout);
		}
	}
	else
	{
		UE_LOG(LogHordePhase, Warning, TEXT("PhaseComponent BeginPlay on CLIENT (state machine stays on server)."));
	}
}

void UHordeGamePhaseComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UUserWidget* Bar : HealthBars)
	{
		if (IsValid(Bar))
		{
			Bar->RemoveFromParent();
		}
	}
	HealthBars.Reset();
	Super::EndPlay(EndPlayReason);
}

void UHordeGamePhaseComponent::UpdatePlayerHealthBars()
{
	UGameInstance* Game = GetWorld()->GetGameInstance();
	if (!Game || !HealthBarClass || !Game->GetGameViewportClient())
	{
		return;
	}
	HealthBars.RemoveAll([](UUserWidget* Bar)
	{
		if (!IsValid(Bar))
		{
			return true;
		}
		if (!Bar->GetOwningPlayer() || !Bar->IsInViewport())
		{
			Bar->RemoveFromParent();
			return true;
		}
		return false;
	});
	for (ULocalPlayer* Local : Game->GetLocalPlayers())
	{
		APlayerController* PC = Local ? Local->GetPlayerController(GetWorld()) : nullptr;
		if (!PC || !PC->GetPawn() || HealthBars.ContainsByPredicate(
			[PC](const UUserWidget* Bar) { return Bar->GetOwningPlayer() == PC; }))
		{
			continue;
		}
		const ULyraHealthComponent* Health = ULyraHealthComponent::FindHealthComponent(PC->GetPawn());
		if (!Health || Health->GetMaxHealth() <= 0.f)
		{
			continue;
		}
		UUserWidget* Bar = CreateWidget<UUserWidget>(PC, HealthBarClass);
		if (Bar && Bar->AddToPlayerScreen())
		{
			Bar->SetPositionInViewport(FVector2D(40.f, -36.f), false);
			Bar->SetAnchorsInViewport(FAnchors(0.f, 1.f));
			Bar->SetAlignmentInViewport(FVector2D(0.f, 1.f));
			Bar->SetVisibility(ESlateVisibility::HitTestInvisible);
			HealthBars.Add(Bar);
		}
	}
}

void UHordeGamePhaseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Dedicated Server 没有视口，打印没有意义；Listen Server / 单机 / 客户端都显示。
	if (GetNetMode() != NM_DedicatedServer && GEngine)
	{
		UpdatePlayerHealthBars();
		DrawScreenDebugOverlay();
	}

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
	{
		// 满员立即开局，否则等超时强制开局（避免死等机器人）
		const int32 PlayerCount = GameState->PlayerArray.Num();
		if (PlayerCount >= RequiredPlayers || ServerNow >= PhaseEndServerTime)
		{
			UE_LOG(LogHordePhase, Warning,
				TEXT("WaitingForPlayers -> Warmup. Players=%d Required=%d Reason=%s"),
				PlayerCount, RequiredPlayers,
				PlayerCount >= RequiredPlayers ? TEXT("Full") : TEXT("Timeout"));

			TransitionToPhase(EHordeGamePhase::Warmup);
		}
		break;
	}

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

	if (AHordeGameMode* HordeGameMode = Cast<AHordeGameMode>(GameMode))
	{
		// 统一走 AHordeGameMode：清尸体 -> RestartPlayer -> Horde 出生评分
		HordeGameMode->RespawnAllDeadPlayers();
	}
	else
	{
		// 关卡忘记指定 AHordeGameMode 时的兜底，避免整个流程卡死
		for (APlayerState* PlayerState : GameState->PlayerArray)
		{
			APlayerController* PlayerController = Cast<APlayerController>(PlayerState ? PlayerState->GetOwner() : nullptr);
			if (PlayerController && PlayerController->GetPawn() == nullptr)
			{
				GameMode->RestartPlayer(PlayerController);
			}
		}
	}

	// 复活之后再补弹，保证新 Pawn 的 ASC 已经初始化
	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		APlayerController* PlayerController = Cast<APlayerController>(PlayerState ? PlayerState->GetOwner() : nullptr);
		if (PlayerController)
		{
			RefillAmmoForPlayer(PlayerController);
		}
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

		if (const ULyraHealthComponent* HealthComp = ULyraHealthComponent::FindHealthComponent(Pawn))
		{
			if (HealthComp->IsDeadOrDying())
			{
				continue;
			}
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

FString UHordeGamePhaseComponent::GetPhaseDisplayName(EHordeGamePhase Phase)
{
	switch (Phase)
	{
	case EHordeGamePhase::WaitingForPlayers: return TEXT("WaitingForPlayers");
	case EHordeGamePhase::Warmup:            return TEXT("Warmup");
	case EHordeGamePhase::WaveActive:        return TEXT("WaveActive");
	case EHordeGamePhase::Intermission:      return TEXT("Intermission");
	case EHordeGamePhase::Extraction:        return TEXT("Extraction");
	case EHordeGamePhase::GameOver:          return TEXT("GameOver");
	default:                                 return TEXT("Unknown");
	}
}

void UHordeGamePhaseComponent::DrawScreenDebugOverlay() const
{
	// 固定 Key 让每帧覆盖同一条消息，不会刷屏堆积。
	static constexpr int32 PhaseOverlayKey = 0x484F5244; // 'HORD'

	const float Remaining = GetRemainingPhaseTime();
	const FString PhaseName = GetPhaseDisplayName(CurrentPhase);

	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const int32 PlayerCount = GameState ? GameState->PlayerArray.Num() : -1;

	FString Message = FString::Printf(
		TEXT("[Horde] Phase: %s | Remaining: %.1fs | Wave: %d/%d | Players: %d/%d"),
		*PhaseName, Remaining, GetCurrentWaveIndex(), WaveDurations.Num(),
		PlayerCount, RequiredPlayers);

	if (CurrentPhase == EHordeGamePhase::Extraction)
	{
		Message += FString::Printf(TEXT(" | Extraction: %.0f%%"), GetExtractionProgress() * 100.0f);
	}

	const FColor TextColor = (Remaining <= 5.0f) ? FColor::Red : FColor::Cyan;
	GEngine->AddOnScreenDebugMessage(PhaseOverlayKey, 0.0f, TextColor, Message, false);
}

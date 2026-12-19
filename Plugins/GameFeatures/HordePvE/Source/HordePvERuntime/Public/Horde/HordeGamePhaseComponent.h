// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/GameStateComponent.h"

#include "HordeGamePhaseComponent.generated.h"

class AActor;
class AController;
class AGameStateBase;
class APlayerController;
class APawn;
class UAbilitySystemComponent;
class UGameplayEffect;
class UUserWidget;

UENUM(BlueprintType)
enum class EHordeGamePhase : uint8
{
	WaitingForPlayers,
	Warmup,
	WaveActive,
	Intermission,
	Extraction,
	GameOver
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnHordePhaseChanged, EHordeGamePhase, NewPhase, EHordeGamePhase, OldPhase);

/**
 * 服务端权威的波次状态机。
 *
 * 倒计时不同步"每秒递减的剩余时间"，而是只在阶段切换时复制一次
 * PhaseEndServerTime。客户端用 PhaseEndServerTime - ServerWorldTimeSeconds
 * 本地求差，避免高频属性复制造成的网络抖动。
 */
UCLASS(BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class HORDEPVERUNTIME_API UHordeGamePhaseComponent : public UGameStateComponent
{
	GENERATED_BODY()

public:
	UHordeGamePhaseComponent(const FObjectInitializer& ObjectInitializer);

	//~UActorComponent interface
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~End of UActorComponent interface

	/** 客户端本地计算的平滑剩余时间（秒） */
	UFUNCTION(BlueprintPure, Category = "Horde|Phase")
	float GetRemainingPhaseTime() const;

	EHordeGamePhase GetCurrentPhase() const { return CurrentPhase; }

	/** 当前波次，1 ~ WaveDurations.Num()；非战斗阶段保留上一波的值 */
	UFUNCTION(BlueprintPure, Category = "Horde|Phase")
	int32 GetCurrentWaveIndex() const { return CurrentWaveIndex; }

	/** 撤离阶段的完成度 0.0 ~ 1.0 */
	UFUNCTION(BlueprintPure, Category = "Horde|Phase")
	float GetExtractionProgress() const { return ExtractionProgress; }

	/** 把阶段枚举转成可读文本 */
	UFUNCTION(BlueprintPure, Category = "Horde|Phase")
	static FString GetPhaseDisplayName(EHordeGamePhase Phase);

	/** 每帧把当前阶段与剩余时间直接打印到屏幕（GEngine->AddOnScreenDebugMessage） */
	void DrawScreenDebugOverlay() const;

	UPROPERTY(BlueprintAssignable, Category = "Horde|Phase")
	FOnHordePhaseChanged OnPhaseChanged;

protected:
	void UpdatePlayerHealthBars();

	UPROPERTY()
	TSubclassOf<UUserWidget> HealthBarClass;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UUserWidget>> HealthBars;

	/** 仅服务端执行 */
	void TransitionToPhase(EHordeGamePhase NewPhase);
	void HandleIntermissionStart();
	void HandleExtractionTick(float DeltaTime);
	void RefillAmmoForPlayer(AController* Player);
	void SetPhaseEndTime(float DurationSeconds);

	UFUNCTION()
	void OnRep_CurrentPhase(EHordeGamePhase OldPhase);

	UPROPERTY(ReplicatedUsing = OnRep_CurrentPhase, BlueprintReadOnly, Category = "Horde|Phase")
	EHordeGamePhase CurrentPhase = EHordeGamePhase::WaitingForPlayers;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Horde|Phase")
	int32 CurrentWaveIndex = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Horde|Phase")
	float PhaseEndServerTime = 0.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Horde|Phase")
	float ExtractionProgress = 0.0f;

	// ---- 配置 ----
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config", meta = (ClampMin = "1"))
	int32 RequiredPlayers = 5;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	float WaitingForPlayersTimeout = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	float WarmupDuration = 10.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	float IntermissionDuration = 15.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	float ExtractionTimeout = 120.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	float GameOverDuration = 10.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config", meta = (ClampMin = "1.0"))
	float ExtractionDuration = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	float ExtractionRadius = 800.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	FVector ExtractionCenter = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	TArray<float> WaveDurations;

	/** 留空则不执行补弹；可在 GameFeatureData / 蓝图里指定一个补满弹药的 GE */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config")
	TSubclassOf<UGameplayEffect> AmmoRefillEffect;
};

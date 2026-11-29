// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Player/LyraPlayerSpawningManagerComponent.h"

#include "HordePlayerSpawningManagerComponent.generated.h"

class AActor;
class AController;
class ALyraPlayerStart;
class UObject;

/**
 * 5 人小队的出生点选择策略。
 *
 * 通过 GameFeatureAction_AddComponents 挂到 ALyraGameState 上；
 * Lyra 的 GameMode 会在 ChoosePlayerStart 时自动代理到这个组件。
 */
UCLASS(BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class HORDEPVERUNTIME_API UHordePlayerSpawningManagerComponent : public ULyraPlayerSpawningManagerComponent
{
	GENERATED_BODY()

public:
	UHordePlayerSpawningManagerComponent(const FObjectInitializer& ObjectInitializer);

protected:
	virtual AActor* OnChoosePlayerStart(AController* Player, TArray<ALyraPlayerStart*>& PlayerStarts) override;

	/** 战中复活时距队友重心的最佳距离 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config", meta = (ClampMin = "0.0"))
	float IdealSquadDistance = 900.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config", meta = (ClampMin = "0.0"))
	float MinSquadDistance = 500.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Config", meta = (ClampMin = "0.0"))
	float MaxSquadDistance = 1500.0f;
};

// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Player/LyraPlayerSpawningManagerComponent.h"

#include "HordePlayerSpawningManagerComponent.generated.h"

class AActor;
class AController;
class ALyraPlayerStart;
class UObject;

/**
 * 5 人小队的出生点选择策略，由 AHordeGameState 在构造时创建。
 *
 * 开局：优先 Horde.Spawn.Initial 标记的安全出生点；
 * 战中复活：围绕存活队友的几何重心，偏好 IdealSquadRespawnDistance 附近的位置。
 */
UCLASS(BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class HORDEPVERUNTIME_API UHordePlayerSpawningManagerComponent : public ULyraPlayerSpawningManagerComponent
{
	GENERATED_BODY()

public:
	UHordePlayerSpawningManagerComponent(const FObjectInitializer& ObjectInitializer);

protected:
	virtual AActor* OnChoosePlayerStart(AController* Player, TArray<ALyraPlayerStart*>& PlayerStarts) override;

	/** 战中复活时距存活队友几何重心的理想距离（cm） */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Spawning", meta = (ClampMin = "0.0"))
	float IdealSquadRespawnDistance = 900.0f;

	/** 低于 / 高于该距离额外扣分，用于避开贴脸与过远出生 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Spawning", meta = (ClampMin = "0.0"))
	float MinSquadDistance = 500.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Spawning", meta = (ClampMin = "0.0"))
	float MaxSquadDistance = 1500.0f;

	/** 战中复活时对开局安全区出生点的扣分，避免全队被刷回同一个角落 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Spawning", meta = (ClampMin = "0.0"))
	float InitialStartPenalty = 500.0f;
};

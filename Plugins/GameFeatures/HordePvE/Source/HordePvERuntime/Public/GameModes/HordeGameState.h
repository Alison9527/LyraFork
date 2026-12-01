// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameModes/LyraGameState.h"

#include "HordeGameState.generated.h"

class UHordePlayerSpawningManagerComponent;
class UHordeGamePhaseComponent;

/**
 * AHordeGameState
 *
 * 在自己的构造函数里创建战术出生管理器，替代 GameFeatureAction_AddComponents 动态挂载。
 * 零修改 LyraGame：关卡 World Settings 指定 GameMode Override = AHordeGameMode 即可生效。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeGameState : public ALyraGameState
{
	GENERATED_BODY()

public:
	AHordeGameState(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 获取本 GameState 上的战术出生组件（始终在场，服务端权威） */
	UFUNCTION(BlueprintPure, Category = "Horde|Spawning")
	UHordePlayerSpawningManagerComponent* GetHordeSpawningManager() const { return HordeSpawningManager; }

	/** 获取本 GameState 上的波次阶段组件（始终在场，服务端权威） */
	UFUNCTION(BlueprintPure, Category = "Horde|Phase")
	UHordeGamePhaseComponent* GetHordePhaseComponent() const { return HordePhaseComponent; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Horde|Spawning")
	TObjectPtr<UHordePlayerSpawningManagerComponent> HordeSpawningManager;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Phase")
	TObjectPtr<UHordeGamePhaseComponent> HordePhaseComponent;
};

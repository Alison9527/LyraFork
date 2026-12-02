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
 * 阶段组件 UHordeGamePhaseComponent 由 GameFeatureAction_AddComponents 运行时挂载，
 * GameState 本身不创建、不持有该组件，只提供只读查找接口。
 * 关卡 World Settings 仍需指定 GameMode Override = AHordeGameMode。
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

	/**
	 * 查找由 GameFeatureAction_AddComponents 动态挂载的阶段组件。
	 * 这里只做查找，不创建也不持有；未挂载 GameFeature 时返回 nullptr。
	 */
	UFUNCTION(BlueprintPure, Category = "Horde|Phase")
	UHordeGamePhaseComponent* GetHordePhaseComponent() const;

private:
	UPROPERTY(VisibleAnywhere, Category = "Horde|Spawning")
	TObjectPtr<UHordePlayerSpawningManagerComponent> HordeSpawningManager;
};

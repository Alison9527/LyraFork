// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameModes/LyraGameMode.h"

#include "HordeGameMode.generated.h"

/**
 * AHordeGameMode
 *
 * 仅负责把默认 GameState 换成 AHordeGameState（后者自带战术出生组件），
 * 并提供波次流程使用的服务端权威辅助接口。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeGameMode : public ALyraGameMode
{
	GENERATED_BODY()

public:
	AHordeGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GenericPlayerInitialization(AController* NewPlayer) override;

	/** 休整期调用：清理尸体 Pawn 并让阵亡玩家重新走 ChoosePlayerStart 流程 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Horde|GameMode")
	void RespawnAllDeadPlayers();

	/** 统计存活且可战斗的玩家数；无 HealthComponent 的 Pawn 也计为存活 */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "Horde|GameMode")
	int32 GetAlivePlayerCount() const;
};

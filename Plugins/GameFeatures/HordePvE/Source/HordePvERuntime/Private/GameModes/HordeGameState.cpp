// Copyright Epic Games, Inc. All Rights Reserved.

#include "GameModes/HordeGameState.h"

#include "Horde/HordeGamePhaseComponent.h"
#include "Player/HordePlayerSpawningManagerComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeGameState)

AHordeGameState::AHordeGameState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 注意：这份 Lyra 的 ALyraGameState 并没有名为 "PlayerSpawningManagerComponent" 的
	// 默认子对象，ObjectInitializer.SetDefaultSubobjectClass 找不到目标、不会生效。
	// 因此这里直接 CreateDefaultSubobject，让 ALyraGameMode::ChoosePlayerStart 的
	// FindComponentByClass<ULyraPlayerSpawningManagerComponent>() 必然命中我们的子类。
	HordeSpawningManager = ObjectInitializer.CreateDefaultSubobject<UHordePlayerSpawningManagerComponent>(
		this, TEXT("HordePlayerSpawningManagerComponent"));

	check(HordeSpawningManager);

	// 阶段组件同样直接创建：原先依赖 GameFeatureData 里的 AddComponents 挂到 ALyraGameState，
	// 那条配置一旦没配好，BeginPlay 就不会执行、倒计时永远停在默认 WaitingForPlayers。
	// 放进 GameState 构造后，只要 World Settings 用了 AHordeGameMode 就必然存在。
	HordePhaseComponent = ObjectInitializer.CreateDefaultSubobject<UHordeGamePhaseComponent>(
		this, TEXT("HordeGamePhaseComponent"));

	check(HordePhaseComponent);
}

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
}

UHordeGamePhaseComponent* AHordeGameState::GetHordePhaseComponent() const
{
	// 阶段组件由 GameFeatureAction_AddComponents 在 GameFeature 激活时动态挂载。
	// GameState 不创建它，因此这里只按类型查找，GameFeature 未激活时自然返回 nullptr。
	return FindComponentByClass<UHordeGamePhaseComponent>();
}

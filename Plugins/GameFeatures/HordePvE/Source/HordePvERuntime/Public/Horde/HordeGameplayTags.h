// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * HordePvE 原生 GameplayTags。
 *
 * 这些标签在模块加载时由 FNativeGameplayTag 的静态构造自动注册到
 * UGameplayTagsManager，无需修改主工程的 DefaultGameplayTags.ini。
 * 定义必须放在 Private/HordeGameplayTags.cpp 中。
 */
namespace HordeGameplayTags
{
	// 波次阶段标签
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Phase_WaitingForPlayers);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Phase_Warmup);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Phase_WaveActive);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Phase_Intermission);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Phase_Extraction);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Phase_GameOver);

	// 出生点标签：打在 ALyraPlayerStart 的 StartPointTags 上
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Spawn_Initial);

	// 伤害 SetByCaller 与武器弹药标签
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Weapon_MagazineAmmo);
	HORDEPVERUNTIME_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Weapon_SpareAmmo);
}

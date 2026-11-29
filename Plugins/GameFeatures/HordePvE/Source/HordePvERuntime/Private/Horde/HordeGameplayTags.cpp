// Copyright Epic Games, Inc. All Rights Reserved.

#include "Horde/HordeGameplayTags.h"

namespace HordeGameplayTags
{
	UE_DEFINE_GAMEPLAY_TAG(Phase_WaitingForPlayers, "Horde.Phase.WaitingForPlayers");
	UE_DEFINE_GAMEPLAY_TAG(Phase_Warmup,            "Horde.Phase.Warmup");
	UE_DEFINE_GAMEPLAY_TAG(Phase_WaveActive,        "Horde.Phase.WaveActive");
	UE_DEFINE_GAMEPLAY_TAG(Phase_Intermission,      "Horde.Phase.Intermission");
	UE_DEFINE_GAMEPLAY_TAG(Phase_Extraction,        "Horde.Phase.Extraction");
	UE_DEFINE_GAMEPLAY_TAG(Phase_GameOver,          "Horde.Phase.GameOver");

	UE_DEFINE_GAMEPLAY_TAG(Spawn_Initial, "Horde.Spawn.Initial");

	UE_DEFINE_GAMEPLAY_TAG(Data_Damage,         "Horde.Data.Damage");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_MagazineAmmo, "Horde.Weapon.MagazineAmmo");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_SpareAmmo,    "Horde.Weapon.SpareAmmo");
}

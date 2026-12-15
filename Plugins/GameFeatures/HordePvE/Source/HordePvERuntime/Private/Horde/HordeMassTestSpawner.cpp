// Copyright Epic Games, Inc. All Rights Reserved.

#include "Horde/HordeMassTestSpawner.h"

#include "AI/HordeAILog.h"
#include "Horde/HordeZombieSimulation.h"
#include "Engine/World.h"
#include "Mass/EntityHandle.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityTemplate.h"
#include "MassProcessor.h"
#include "MassSpawnerSubsystem.h"
#include "MassSpawnerTypes.h"
#include "NavigationSystem.h"
#include "StructUtils/InstancedStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeMassTestSpawner)

AHordeMassTestSpawner::AHordeMassTestSpawner()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.bAllowTickOnDedicatedServer = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	PrimaryActorTick.TickInterval = 0.05f;
	WavePopulations = { 320, 640, 1024 };
}

void AHordeMassTestSpawner::BeginPlay()
{
	Super::BeginPlay();

	// A non-replicating level actor can have ROLE_Authority even on a client.
	if (bSpawnOnBeginPlay && HasAuthority() && GetNetMode() != NM_Client)
	{
		if (bUseZombieWaves && GetWorld()->GetMapName().EndsWith(TEXT("L_Expanse_Horde")))
		{
			ZombieSimulation = MakeShared<FHordeZombieSimulation>();
			SetActorTickEnabled(true);
			return;
		}
		SpawnHorde();
	}
}

void AHordeMassTestSpawner::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (ZombieSimulation && HasAuthority())
	{
		ZombieSimulation->Tick(*this, DeltaSeconds);
	}
}

void AHordeMassTestSpawner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ZombieSimulation)
	{
		ZombieSimulation->Clear(*GetWorld());
		ZombieSimulation.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

int32 AHordeMassTestSpawner::SpawnHorde()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority() || GetNetMode() == NM_Client)
	{
		return 0;
	}

	UMassEntityConfigAsset* ConfigAsset = EntityConfig.LoadSynchronous();
	if (!ConfigAsset)
	{
		UE_LOG(LogHordeAI, Error, TEXT("[TestSpawner] EntityConfig is not set or failed to load: %s"), *EntityConfig.ToString());
		return 0;
	}

	const FMassEntityTemplate& Template = ConfigAsset->GetConfig().GetOrCreateEntityTemplate(*World);

	FMassTransformsSpawnData SpawnData;
	SpawnData.bRandomize = false;

	const FVector Origin = GetActorLocation();
	UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FVector Offset = FVector::ZeroVector;
		if (Count > 1)
		{
			Offset = FMath::VRand() * FMath::FRandRange(0.0f, SpawnRadius);
		}
		Offset.Z = 0.0f;

		FVector SpawnLocation = Origin + Offset;

		// 出生点必须落在 NavMesh 上，否则 PathFollow 直接失败。
		// 向下投影到导航网格表面，投影不到时保留原位置并打警告，方便肉眼核对。
		FNavLocation NavLocation;
		if (NavSys && NavSys->ProjectPointToNavigation(SpawnLocation, NavLocation, FVector(100.0f, 100.0f, 500.0f)))
		{
			SpawnLocation = NavLocation.Location;
		}
		else
		{
			UE_LOG(LogHordeAI, Warning, TEXT("[TestSpawner] Failed to project spawn point %s onto navmesh"), *SpawnLocation.ToString());
		}

		SpawnData.Transforms.Add(FTransform(FRotator::ZeroRotator, SpawnLocation));
	}

	UMassSpawnerSubsystem* SpawnerSubsystem = World->GetSubsystem<UMassSpawnerSubsystem>();
	if (!SpawnerSubsystem)
	{
		UE_LOG(LogHordeAI, Error, TEXT("[TestSpawner] UMassSpawnerSubsystem unavailable"));
		return 0;
	}

	TArray<FMassEntityHandle> OutEntities;
	TSharedPtr<FMassEntityManager::FEntityCreationContext> CreationContext =
		SpawnerSubsystem->SpawnEntities(
			Template.GetTemplateID(),
			SpawnData.Transforms.Num(),
			FConstStructView::Make(SpawnData),
			TSubclassOf<UMassProcessor>(),
			OutEntities);
	CreationContext.Reset();

	UE_LOG(LogHordeAI, Log, TEXT("[TestSpawner] Spawned %d entities at %s (config=%s)"),
		OutEntities.Num(), *Origin.ToString(), *GetNameSafe(ConfigAsset));

	return OutEntities.Num();
}

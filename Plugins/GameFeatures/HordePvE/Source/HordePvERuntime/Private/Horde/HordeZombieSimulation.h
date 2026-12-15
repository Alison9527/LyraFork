// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AI/HordeCrowdField.h"
#include "Mass/EntityHandle.h"
#include "MassEntityQuery.h"
#include "Mass/HordeMassFragments.h"
#include "HordeZombieSimulation.generated.h"

class AHordeMassTestSpawner;
class AMassReplicationManager;
class APawn;

// Only the wave archetype has this fragment. Legacy StateTree agents retain their own movement pipeline.
USTRUCT()
struct FHordeZombieFragment : public FMassFragment
{
	GENERATED_BODY()

	float RunSpeed = 0.f;
	float NextAttack = 0.f;
	float StrikeTime = 0.f;
	uint32 AttackTarget = 0;
};

/** One local Mass query per authoritative arena, executed between PostPhysics and FrameEnd. */
class FHordeZombieSimulation
{
public:
	void Tick(AHordeMassTestSpawner& Spawner, float DeltaSeconds);
	void Clear(UWorld& World);

private:
	struct FNeighbor
	{
		FVector Position;
		int32 Next;
		int32 ID;
	};

	void SpawnBatch(FMassEntityManager& Entities, AMassReplicationManager& Manager, int32 Count, int32 Wave);
	void Step(FMassEntityManager& Entities, AMassReplicationManager& Manager, float DeltaSeconds, float Now);
	void AddNeighbor(const FVector& Position, int32 ID);
	FVector Separation(const FVector& Position, int32 ID) const;
	void Strike(APawn& Pawn, AMassReplicationManager& Manager, float Now);

	FHordeCrowdField Field;
	TUniquePtr<FMassEntityQuery> Query;
	FMassArchetypeHandle Archetype;
	TWeakObjectPtr<AMassReplicationManager> Replication;
	TMap<int32, FMassEntityHandle> Members;
	TArray<FNeighbor> Neighbors;
	TMap<FIntPoint, int32> Grid;
	TArray<FVector> Goals;
	TArray<TWeakObjectPtr<APawn>> Players;
	TMap<TWeakObjectPtr<APawn>, float> LastStrike;
	FRandomStream Random{7429};
	float SpawnCredit = 0.f;
	int32 Population = 0;
	int32 LastWave = 0;
};

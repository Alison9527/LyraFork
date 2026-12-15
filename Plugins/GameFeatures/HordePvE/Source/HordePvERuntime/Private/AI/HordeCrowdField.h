// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UWorld;

/** Shared, flat navigation field for L_Expanse_Horde. Positions are at foot level. */
class FHordeCrowdField
{
public:
	static constexpr float FloorZ = -40.0f;

	bool Prepare(UWorld& World);
	void SetGoals(TConstArrayView<FVector> Feet);
	bool IsReachable(const FVector& Position) const;
	FVector GetDirection(const FVector& Position, int32& OutGoalIndex) const;
	FVector ConstrainMove(const FVector& From, const FVector& Desired) const;

private:
	// Leave one blocked cell around the playable grid for unchecked neighbour lookups.
	static constexpr int32 CellSize = 80;
	static constexpr int32 HalfX = 109;
	static constexpr int32 HalfY = 146;
	static constexpr int32 Width = 2 * HalfX + 3;
	static constexpr int32 Height = 2 * HalfY + 3;
	static constexpr int32 Blocked = -2;

	static int32 CellAt(const FVector& Point);
	static FVector Center(int32 Cell);
	bool IsClear(const FVector& From, const FVector& To) const;
	int32 NextTile = 0;
	bool bReady = false;
	FBox2D ObstacleBounds{ForceInit};
	TArray<int32> Terrain;
	TArray<int32> GoalByCell;
	TArray<int32> NextCell;
	TArray<int32> Frontier;
	TArray<int32> GoalCells;
	TArray<FVector> GoalPositions;
};

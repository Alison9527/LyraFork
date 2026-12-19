// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/HordeCrowdField.h"

#include "AI/HordeAILog.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

int32 FHordeCrowdField::CellAt(const FVector& Point)
{
	const int32 X = FMath::FloorToInt(Point.X / CellSize + 0.5) + HalfX + 1;
	const int32 Y = FMath::FloorToInt(Point.Y / CellSize + 0.5) + HalfY + 1;
	return X > 0 && X < Width - 1 && Y > 0 && Y < Height - 1 ? Y * Width + X : 0;
}

FVector FHordeCrowdField::Center(int32 Cell)
{
	return FVector((Cell % Width - HalfX - 1) * CellSize, (Cell / Width - HalfY - 1) * CellSize, FloorZ);
}

bool FHordeCrowdField::Prepare(UWorld& World)
{
	if (bReady)
	{
		return true;
	}

	constexpr int32 TileSize = 8;
	constexpr int32 TilesX = (Width - 2 + TileSize - 1) / TileSize;
	constexpr int32 TilesY = (Height - 2 + TileSize - 1) / TileSize;
	if (NextTile == 0)
	{
		Terrain.Init(Blocked, Width * Height);
	}

	// The arena has a single continuous floor. Probe above it, expanding the footprint
	// for agent clearance. Empty tiles require just one physics query for all 64 cells.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HordeCrowdField), false);
	Params.MobilityType = EQueryMobilityType::Static;
	// A stationary pawn can still be returned by a Chaos overlap. Never bake
	// players into the arena, especially the 3x3 cells around the initial goal.
	for (TActorIterator<APawn> It(&World); It; ++It)
	{
		Params.AddIgnoredActor(*It);
	}
	auto IsBlocked = [&](const FVector& Base, int32 Columns, int32 Rows)
	{
		const FVector Extent(Columns * CellSize * 0.5 + 26.0, Rows * CellSize * 0.5 + 26.0, 83.0);
		return World.OverlapBlockingTestByChannel(Base + FVector(0, 0, 87), FQuat::Identity,
			ECC_Pawn, FCollisionShape::MakeBox(Extent), Params);
	};

	const int32 EndTile = FMath::Min(NextTile + 32, TilesX * TilesY);
	for (; NextTile < EndTile; ++NextTile)
	{
		const int32 X0 = 1 + (NextTile % TilesX) * TileSize;
		const int32 Y0 = 1 + (NextTile / TilesX) * TileSize;
		const int32 X1 = FMath::Min(X0 + TileSize, Width - 1);
		const int32 Y1 = FMath::Min(Y0 + TileSize, Height - 1);
		const FVector Mid = (Center(Y0 * Width + X0) + Center((Y1 - 1) * Width + X1 - 1)) * 0.5;
		const bool bCheckCells = IsBlocked(Mid, X1 - X0, Y1 - Y0);
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			for (int32 X = X0; X < X1; ++X)
			{
				const int32 Cell = Y * Width + X;
				Terrain[Cell] = bCheckCells && IsBlocked(Center(Cell), 1, 1) ? Blocked : INDEX_NONE;
				if (Terrain[Cell] == Blocked)
				{
					const FVector2D Point(Center(Cell));
					const FVector2D Radius(CellSize * 0.5, CellSize * 0.5);
					ObstacleBounds += Point - Radius;
					ObstacleBounds += Point + Radius;
				}
			}
		}
	}

	if (NextTile == TilesX * TilesY)
	{
		GoalByCell = Terrain;
		NextCell.SetNumUninitialized(Terrain.Num());
		Frontier.Reserve(Terrain.Num());
		bReady = true;
	}
	return bReady;
}

void FHordeCrowdField::SetGoals(TConstArrayView<FVector> Feet)
{
	if (!bReady)
	{
		return;
	}

	bool bChanged = Feet.Num() != GoalCells.Num();
	GoalCells.SetNumZeroed(Feet.Num());
	GoalPositions.SetNumUninitialized(Feet.Num());
	for (int32 Index = 0; Index < Feet.Num(); ++Index)
	{
		const int32 RawCell = CellAt(Feet[Index]);
		int32 Cell = RawCell;
		// A player's capsule can stand closer to an obstacle than a full grid cell.
		if (RawCell && Terrain[RawCell] == Blocked)
		{
			double Best = TNumericLimits<double>::Max();
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					const int32 Candidate = RawCell + DY * Width + DX;
					const double Distance = FVector::DistSquared2D(Center(Candidate), Feet[Index]);
					if (Terrain[Candidate] != Blocked && Distance < Best)
					{
						Best = Distance;
						Cell = Candidate;
					}
				}
			}
		}
		bChanged |= GoalCells[Index] != Cell;
		GoalCells[Index] = Cell;
		GoalPositions[Index] = Cell == RawCell ? Feet[Index] : Center(Cell);
	}
	if (!bChanged)
	{
		return;
	}

	// Multi-source flood. Insert in player order to break equal-cost ties consistently.
	GoalByCell = Terrain;
	Frontier.Reset();
	for (int32 Index = 0; Index < GoalCells.Num(); ++Index)
	{
		const int32 Cell = GoalCells[Index];
		if (GoalByCell[Cell] == INDEX_NONE)
		{
			GoalByCell[Cell] = Index;
			NextCell[Cell] = Cell;
			Frontier.Add(Cell);
		}
	}
	constexpr int32 Offsets[] = { 1, -1, Width, -Width };
	for (int32 Head = 0; Head < Frontier.Num(); ++Head)
	{
		const int32 Cell = Frontier[Head];
		for (const int32 Offset : Offsets)
		{
			const int32 Neighbour = Cell + Offset;
			if (GoalByCell[Neighbour] == INDEX_NONE)
			{
				GoalByCell[Neighbour] = GoalByCell[Cell];
				NextCell[Neighbour] = Cell;
				Frontier.Add(Neighbour);
			}
		}
	}
	UE_LOG(LogHordeAI, Verbose, TEXT("[Zombie] Goals=%d reachable cells=%d"), GoalCells.Num(), Frontier.Num());
}

bool FHordeCrowdField::IsReachable(const FVector& Position) const
{
	return bReady && GoalByCell[CellAt(Position)] >= 0;
}

bool FHordeCrowdField::IsClear(const FVector& From, const FVector& To) const
{
	int32 Cell = CellAt(From);
	const int32 End = CellAt(To);
	if (Terrain[Cell] == Blocked || Terrain[End] == Blocked)
	{
		return false;
	}
	if (Cell == End || !ObstacleBounds.bIsValid
		|| FMath::Max(From.X, To.X) < ObstacleBounds.Min.X || FMath::Min(From.X, To.X) > ObstacleBounds.Max.X
		|| FMath::Max(From.Y, To.Y) < ObstacleBounds.Min.Y || FMath::Min(From.Y, To.Y) > ObstacleBounds.Max.Y)
	{
		return true;
	}

	// Traverse each crossed cell boundary, including both sides of exact corner hits.
	const FVector Delta = To - From;
	const int32 SX = Delta.X > 0 ? 1 : -1;
	const int32 SY = Delta.Y > 0 ? 1 : -1;
	const FVector StartCenter = Center(Cell);
	double DX = (CellSize * 0.5 + SX * (StartCenter.X - From.X)) * FMath::Abs(Delta.Y);
	double DY = (CellSize * 0.5 + SY * (StartCenter.Y - From.Y)) * FMath::Abs(Delta.X);
	while (Cell != End)
	{
		const bool bStepX = Cell % Width != End % Width && (Cell / Width == End / Width || DX <= DY);
		const bool bStepY = Cell / Width != End / Width && (Cell % Width == End % Width || DY <= DX);
		if ((bStepX && Terrain[Cell + SX] == Blocked) || (bStepY && Terrain[Cell + SY * Width] == Blocked))
		{
			return false;
		}
		if (bStepX)
		{
			Cell += SX;
			DX += CellSize * FMath::Abs(Delta.Y);
		}
		if (bStepY)
		{
			Cell += SY * Width;
			DY += CellSize * FMath::Abs(Delta.X);
		}
		if (Terrain[Cell] == Blocked)
		{
			return false;
		}
	}
	return true;
}

FVector FHordeCrowdField::GetDirection(const FVector& Position, int32& OutGoalIndex) const
{
	const int32 Cell = CellAt(Position);
	OutGoalIndex = bReady ? GoalByCell[Cell] : INDEX_NONE;
	if (OutGoalIndex < 0)
	{
		OutGoalIndex = INDEX_NONE;
		return FVector::ZeroVector;
	}
	const FVector& Goal = GoalPositions[OutGoalIndex];
	const FVector Aim = IsClear(Position, Goal) ? Goal : Center(NextCell[Cell]);
	return (Aim - Position).GetSafeNormal2D();
}

FVector FHordeCrowdField::ConstrainMove(const FVector& From, const FVector& Desired) const
{
	FVector Result(From.X, From.Y, FloorZ);
	if (!bReady)
	{
		return Result;
	}
	constexpr double LimitX = (HalfX + 0.5) * CellSize - 1.0;
	constexpr double LimitY = (HalfY + 0.5) * CellSize - 1.0;
	const FVector Target(FMath::Clamp(Desired.X, -LimitX, LimitX), FMath::Clamp(Desired.Y, -LimitY, LimitY), FloorZ);
	if (IsClear(Result, Target))
	{
		return Target;
	}
	// Keep tangential motion when crowd separation pushes an agent into a wall.
	if (IsClear(Result, FVector(Target.X, From.Y, FloorZ)))
	{
		Result.X = Target.X;
	}
	else if (IsClear(Result, FVector(From.X, Target.Y, FloorZ)))
	{
		Result.Y = Target.Y;
	}
	return Result;
}

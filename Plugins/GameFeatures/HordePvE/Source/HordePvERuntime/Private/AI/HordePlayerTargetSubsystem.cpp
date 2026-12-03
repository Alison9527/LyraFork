// Copyright Epic Games, Inc. All Rights Reserved.

#include "AI/HordePlayerTargetSubsystem.h"

#include "AI/HordeAILog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Stats/Stats.h"
#include "Subsystems/SubsystemCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordePlayerTargetSubsystem)

DEFINE_LOG_CATEGORY(LogHordeAI);

void UHordePlayerTargetSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	// 向当前世界的 FMassEntityManager 注册本 Subsystem 的类型信息，
	// 否则 MassStateTreeSubsystem 创建动态 Processor 时 GetTypeInfo 会返回空。
	Super::Initialize(Collection);

	// 使用本类自己的 TMassExternalSubsystemTraits 覆盖基类默认 Traits。
	OverrideSubsystemTraits<UHordePlayerTargetSubsystem>(Collection);

	// HordePvE 是运行时动态加载的 GameFeature；World 可能已经 BeginPlay。
	HandleLateCreation();
}

bool UHordePlayerTargetSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (const UWorld* World = Cast<UWorld>(Outer))
	{
		return Super::ShouldCreateSubsystem(Outer) && World->IsGameWorld();
	}
	return false;
}

void UHordePlayerTargetSubsystem::Tick(float DeltaTime)
{
	TimeSinceRefresh += DeltaTime;
	if (TimeSinceRefresh >= RefreshInterval)
	{
		TimeSinceRefresh = 0.0f;
		RefreshPlayerLocations();
	}
}

TStatId UHordePlayerTargetSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHordePlayerTargetSubsystem, STATGROUP_Tickables);
}

void UHordePlayerTargetSubsystem::RefreshPlayerLocations()
{
	UWorld* World = GetWorld();
	PlayerLocations.Reset();
	if (!World)
	{
		return;
	}

	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Pawn = *It;
		if (Pawn && Pawn->IsPlayerControlled())
		{
			PlayerLocations.Add(Pawn->GetActorLocation());
		}
	}

	UE_LOG(LogHordeAI, Verbose, TEXT("[Targets] Refreshed player locations: %d"), PlayerLocations.Num());
}

bool UHordePlayerTargetSubsystem::FindNearestPlayer(const FVector& From, float MaxDistance, FVector& OutLocation) const
{
	bool bFound = false;
	float BestDistanceSq = FMath::Square(FMath::Max(0.0f, MaxDistance));
	for (const FVector& PlayerLocation : PlayerLocations)
	{
		const float DistSq = FVector::DistSquared2D(From, PlayerLocation);
		if (DistSq <= BestDistanceSq)
		{
			BestDistanceSq = DistSq;
			OutLocation = PlayerLocation;
			bFound = true;
		}
	}
	return bFound;
}

// Copyright Epic Games, Inc. All Rights Reserved.

#include "Horde/HordeZombieSimulation.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AI/HordeAILog.h"
#include "Character/LyraHealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Horde/HordeGamePhaseComponent.h"
#include "Horde/HordeMassTestSpawner.h"
#include "LyraGameplayTags.h"
#include "Mass/EntityFragments.h"
#include "Mass/MassReplicationManager.h"
#include "MassCommandBuffer.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassExecutionContext.h"
#include "System/LyraAssetManager.h"
#include "System/LyraGameData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeZombieSimulation)

namespace HordeZombie
{
	static TAutoConsoleVariable<int32> PopulationLimit(TEXT("horde.Zombie.MaxEntities"), 1024,
		TEXT("Server population ceiling per spawner, sampled at wave start. 0 disables the swarm."));
	static TAutoConsoleVariable<int32> WaveOverride(TEXT("horde.Zombie.WaveSize"), 0,
		TEXT("Override wave population at the next wave start. 0 uses the placed spawner's wave settings."));
	static TAutoConsoleVariable<float> StrikeDamage(TEXT("horde.Zombie.Damage"), 5.f,
		TEXT("Damage per completed melee swing; 0 for spectator demos."));

	constexpr float Spacing = 72.f;
	FIntPoint Cell(const FVector& P)
	{
		return FIntPoint(FMath::FloorToInt(P.X / Spacing), FMath::FloorToInt(P.Y / Spacing));
	}
}

void FHordeZombieSimulation::Tick(AHordeMassTestSpawner& Spawner, float DeltaSeconds)
{
	UWorld& World = *Spawner.GetWorld();
	UMassEntitySubsystem* Mass = World.GetSubsystem<UMassEntitySubsystem>();
	if (!Mass || Mass->GetMutableEntityManager().IsProcessing() || !Field.Prepare(World))
	{
		return;
	}

	// The experience adds this component asynchronously after the placed spawner begins play.
	const AGameStateBase* GameState = World.GetGameState();
	const UHordeGamePhaseComponent* Phase = GameState ? GameState->FindComponentByClass<UHordeGamePhaseComponent>() : nullptr;
	if (!Phase || (Phase->GetCurrentPhase() != EHordeGamePhase::WaveActive &&
		Phase->GetCurrentPhase() != EHordeGamePhase::Extraction))
	{
		if (LastWave != 0)
		{
			Clear(World);
		}
		return;
	}

	if (!Replication.IsValid())
	{
		Clear(World);
		Replication = AMassReplicationManager::Get(&World);
		if (!Replication.IsValid())
		{
			return;
		}
	}

	FMassEntityManager& Entities = Mass->GetMutableEntityManager();
	if (!Query)
	{
		const UScriptStruct* Types[] = { FTransformFragment::StaticStruct(), FHordeZombieFragment::StaticStruct(),
			FHordeAIStateFragment::StaticStruct(), FHordeNetworkIDFragment::StaticStruct() };
		Archetype = Entities.CreateArchetype(Types);
		Query = MakeUnique<FMassEntityQuery>(Entities.AsShared());
		Query->AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
		Query->AddRequirement<FHordeZombieFragment>(EMassFragmentAccess::ReadWrite);
		Query->AddRequirement<FHordeAIStateFragment>(EMassFragmentAccess::ReadWrite);
		Query->AddRequirement<FHordeNetworkIDFragment>(EMassFragmentAccess::ReadWrite);
	}

	Goals.Reset();
	Players.Reset();
	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		const ULyraHealthComponent* Health = Pawn ? ULyraHealthComponent::FindHealthComponent(Pawn) : nullptr;
		if (!Health || Health->IsDeadOrDying() || Health->GetHealth() <= 0.f)
		{
			continue;
		}
		FVector Feet = Pawn->GetActorLocation();
		Feet.Z = FHordeCrowdField::FloorZ;
		Goals.Add(Feet);
		Players.Add(Pawn);
	}
	Field.SetGoals(Goals);

	const int32 Wave = FMath::Max(1, Phase->GetCurrentWaveIndex());
	if (LastWave != Wave)
	{
		LastWave = Wave;
		const int32 Requested = Spawner.WavePopulations.IsEmpty() ? 0 :
			Spawner.WavePopulations[FMath::Min(Wave - 1, Spawner.WavePopulations.Num() - 1)];
		const int32 Override = HordeZombie::WaveOverride.GetValueOnGameThread();
		Population = FMath::Clamp(Override > 0 ? Override : Requested, 0,
			FMath::Clamp(HordeZombie::PopulationLimit.GetValueOnGameThread(), 0, 2048));
		UE_LOG(LogHordeAI, Display, TEXT("[Zombie] Wave %d: target population %d"), Wave, Population);
	}

	const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	if (!Goals.IsEmpty() && Members.Num() < Population && Phase->GetCurrentPhase() == EHordeGamePhase::WaveActive)
	{
		SpawnCredit = FMath::Min(32.f, SpawnCredit + Dt * FMath::Clamp(Spawner.SpawnPerSecond, 1, 500));
		const int32 Batch = FMath::Min(Population - Members.Num(), FMath::FloorToInt(SpawnCredit));
		if (Batch > 0)
		{
			SpawnCredit -= Batch;
			SpawnBatch(Entities, *Replication.Get(), Batch, Wave);
		}
	}
	if (!Members.IsEmpty())
	{
		Step(Entities, *Replication.Get(), Dt, World.GetTimeSeconds());
	}
}

void FHordeZombieSimulation::SpawnBatch(FMassEntityManager& Entities, AMassReplicationManager& Manager, int32 Count, int32 Wave)
{
	// The five starts face +X. Gradually open the front into two flanks and then a full ring.
	const float Arc = Wave == 1 ? 36.f : (Wave == 2 ? 105.f : 180.f);
	TArray<FVector, TInlineAllocator<32>> Locations;
	for (int32 Attempt = 0; Attempt < Count * 8 && Locations.Num() < Count; ++Attempt)
	{
		const FVector& Target = Goals[Random.RandRange(0, Goals.Num() - 1)];
		const float Bearing = Random.FRandRange(-Arc, Arc) + (Attempt >= Count * 4 ? 180.f : 0.f);
		const FVector Feet = Target + FRotator(0.f, Bearing, 0.f).Vector() * Random.FRandRange(2800.f, 6300.f);
		if (!Field.IsReachable(Feet) ||
			Goals.ContainsByPredicate([&](const FVector& Goal) { return FVector::DistSquared2D(Goal, Feet) < 2200.f * 2200.f; }))
		{
			continue;
		}
		Locations.Add(Feet);
	}
	if (Locations.IsEmpty())
	{
		return;
	}

	TArray<FMassEntityHandle> Created;
	const auto Creation = Entities.BatchCreateEntities(Archetype, Locations.Num(), Created);
	for (int32 Index = 0; Index < Created.Num(); ++Index)
	{
		const FVector& Feet = Locations[Index];
		const float Yaw = (Goals[0] - Feet).Rotation().Yaw;
		const FMassEntityHandle Entity = Created[Index];
		Entities.GetFragmentDataChecked<FTransformFragment>(Entity).SetTransform(FTransform(FRotator(0.f, Yaw, 0.f), Feet));
		FHordeZombieFragment& Zombie = Entities.GetFragmentDataChecked<FHordeZombieFragment>(Entity);
		Zombie.RunSpeed = Random.FRandRange(270.f, 420.f) + 20.f * (Wave - 1);
		FHordeAIStateFragment& State = Entities.GetFragmentDataChecked<FHordeAIStateFragment>(Entity);
		FHordeNetworkIDFragment& Net = Entities.GetFragmentDataChecked<FHordeNetworkIDFragment>(Entity);
		Net.NetID = Manager.RegisterServerEntity(State.EnemyType, Feet, Yaw, State.MaxHealth, true);
		Members.Add(Net.NetID, Entity);
	}
}

void FHordeZombieSimulation::AddNeighbor(const FVector& Position, int32 ID)
{
	int32& First = Grid.FindOrAdd(HordeZombie::Cell(Position), INDEX_NONE);
	First = Neighbors.Add({Position, First, ID});
}

FVector FHordeZombieSimulation::Separation(const FVector& Position, int32 ID) const
{
	// Previous positions are frozen for the entire step, independent of Mass chunk order.
	FVector Pressure = FVector::ZeroVector;
	const FIntPoint Center = HordeZombie::Cell(Position);
	for (int32 Y = -1; Y <= 1; ++Y)
	{
		for (int32 X = -1; X <= 1; ++X)
		{
			const int32* First = Grid.Find(Center + FIntPoint(X, Y));
			int32 Budget = 16;
			for (int32 I = First ? *First : INDEX_NONE; I != INDEX_NONE && Budget-- > 0; I = Neighbors[I].Next)
			{
				const FNeighbor& Other = Neighbors[I];
				if (Other.ID == ID)
				{
					continue;
				}
				const FVector Delta = Position - Other.Position;
				const double D2 = Delta.SizeSquared2D();
				if (D2 < HordeZombie::Spacing * HordeZombie::Spacing)
				{
					const double Dist = FMath::Sqrt(D2);
					const FVector Away = Dist > 0.01 ? Delta / Dist : FVector(ID < Other.ID ? 1. : -1., 0., 0.);
					Pressure += Away * (1. - Dist / HordeZombie::Spacing);
				}
			}
		}
	}
	return Pressure;
}

void FHordeZombieSimulation::Step(FMassEntityManager& Entities, AMassReplicationManager& Manager, float DeltaSeconds, float Now)
{
	FMassExecutionContext Context = Entities.CreateExecutionContext(DeltaSeconds);
	Neighbors.Reset();
	Grid.Reset();
	TArray<int32> Expired;
	TArray<int32, TInlineAllocator<8>> Strikes;

	Query->ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Net = Chunk.GetFragmentView<FHordeNetworkIDFragment>();
		const auto States = Chunk.GetFragmentView<FHordeAIStateFragment>();
		for (int32 I = 0; I < Net.Num(); ++I)
		{
			if (Members.Contains(Net[I].NetID) && States[I].ActionState != EHordeAIActionState::Dead)
			{
				AddNeighbor(Transforms[I].GetTransform().GetLocation(), Net[I].NetID);
			}
		}
	});

	Query->ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		auto Transforms = Chunk.GetMutableFragmentView<FTransformFragment>();
		auto Agents = Chunk.GetMutableFragmentView<FHordeZombieFragment>();
		auto Network = Chunk.GetMutableFragmentView<FHordeNetworkIDFragment>();
		auto States = Chunk.GetMutableFragmentView<FHordeAIStateFragment>();
		for (int32 I = 0; I < Agents.Num(); ++I)
		{
			FHordeNetworkIDFragment& Net = Network[I];
			const int32 ID = Net.NetID;
			if (!Members.Contains(ID))
			{
				continue;
			}
			FTransform& Transform = Transforms[I].GetMutableTransform();
			FVector Feet = Transform.GetLocation();
			float Yaw = Transform.Rotator().Yaw;
			FHordeAIStateFragment& State = States[I];
			FHordeZombieFragment& Agent = Agents[I];

			if (State.ActionState == EHordeAIActionState::Dead)
			{
				if (Now - State.DeathTime >= Manager.GetCorpseLifetime())
				{
					Expired.Add(ID);
				}
				continue;
			}

			const float Damage = Manager.ConsumeZombieDamage(ID);
			if (Damage > 0.f)
			{
				State.Health = FMath::Max(0.f, State.Health - Damage);
				UE_LOG(LogHordeAI, Verbose, TEXT("[Zombie] NetID=%d damage=%.1f HP=%.1f/%.1f"),
					ID, Damage, State.Health, State.MaxHealth);
				Net.bForceImmediateSync = true;
				if (State.Health <= 0.f)
				{
					State.ActionState = EHordeAIActionState::Dead;
					State.DeathTime = Now;
					Manager.UpdateServerEntity(ID, Feet, Yaw, State.ActionState, 0.f);
					continue;
				}
			}

			int32 GoalIndex = INDEX_NONE;
			const FVector Direction = Field.GetDirection(Feet, GoalIndex);
			APawn* Target = Players.IsValidIndex(GoalIndex) ? Players[GoalIndex].Get() : nullptr;
			float Distance = MAX_flt;
			if (!Target)
			{
				State.ActionState = EHordeAIActionState::Idle;
				Agent.StrikeTime = 0.f;
			}
			else
			{
				const FVector ToGoal = Goals[GoalIndex] - Feet;
				Distance = ToGoal.Size2D();
				const FVector Face = ToGoal.GetSafeNormal2D();
				const bool bClose = Distance <= 138.f && FMath::Abs(Target->GetActorLocation().Z - Feet.Z) < 185.f;
				if (Agent.StrikeTime > 0.f && (!bClose || Agent.AttackTarget != Target->GetUniqueID()))
				{
					Agent.StrikeTime = 0.f;
				}
				if (bClose && Now >= Agent.NextAttack)
				{
					Agent.AttackTarget = Target->GetUniqueID();
					Agent.StrikeTime = Now + 0.42f;
					Agent.NextAttack = Now + Random.FRandRange(1.4f, 2.1f);
				}
				if (Agent.StrikeTime > 0.f && Now >= Agent.StrikeTime)
				{
					Agent.StrikeTime = 0.f;
					const FVector Chest = Feet + FVector(0., 0., 90.);
					FCollisionQueryParams Sight(SCENE_QUERY_STAT(HordeMelee), false, Target);
					Sight.MobilityType = EQueryMobilityType::Static;
					if (!Manager.GetWorld()->LineTraceTestByChannel(Chest, Target->GetActorLocation(), ECC_Visibility, Sight))
					{
						Strikes.AddUnique(GoalIndex);
					}
				}
				State.ActionState = !bClose ? EHordeAIActionState::Chase :
					(Agent.StrikeTime > 0.f ? EHordeAIActionState::AttackWindup : EHordeAIActionState::Attacking);

				// Ease off at the front of the pack. Local pressure pushes the next ranks around it.
				const FVector Pressure = Separation(Feet, ID);
				const float Advance = FMath::Clamp((Distance - 104.f) / 110.f, 0.f, 1.f);
				const FVector Velocity = (Direction * Advance + Pressure * 2.2f).GetClampedToMaxSize(1.) * Agent.RunSpeed;
				FVector Desired = Feet + Velocity * DeltaSeconds;
				if (FVector::DistSquared2D(Desired, Goals[GoalIndex]) < 85.f * 85.f)
				{
					Desired = Goals[GoalIndex] - (Face.IsNearlyZero() ? FVector::ForwardVector : Face) * 85.f;
				}
				Feet = Field.ConstrainMove(Feet, Desired);
				const FVector Heading = bClose ? Face : Direction;
				if (!Heading.IsNearlyZero())
				{
					Yaw = FMath::FixedTurn(Yaw, static_cast<float>(Heading.Rotation().Yaw), 480.f * DeltaSeconds);
				}
				Transform.SetLocation(Feet);
				Transform.SetRotation(FRotator(0.f, Yaw, 0.f).Quaternion());
			}

			// Spawn batches are naturally staggered. Stop sending positions for idle agents.
			const float Interval = Distance < 1400.f ? 0.045f : (Distance < 3500.f ? 0.095f : 0.195f);
			if (Net.bForceImmediateSync || State.ActionState != Net.LastSyncedActionState ||
				(Target && Now - Net.LastSyncTime >= Interval))
			{
				Manager.UpdateServerEntity(ID, Feet, Yaw, State.ActionState, State.Health / FMath::Max(1.f, State.MaxHealth));
				Net.LastSyncedActionState = State.ActionState;
				Net.LastSyncTime = Now;
				Net.bForceImmediateSync = false;
			}
		}
	});

	// GAS callbacks and structural changes are kept outside the chunk traversal.
	for (const int32 Goal : Strikes)
	{
		if (APawn* Pawn = Players[Goal].Get())
		{
			Strike(*Pawn, Manager, Now);
		}
	}
	if (!Expired.IsEmpty())
	{
		TArray<FMassEntityHandle> Removed;
		for (const int32 ID : Expired)
		{
			Removed.Add(Members.FindAndRemoveChecked(ID));
			Manager.UnregisterServerEntity(ID);
		}
		Entities.BatchDestroyEntities(Removed);
	}
}

void FHordeZombieSimulation::Strike(APawn& Pawn, AMassReplicationManager& Manager, float Now)
{
	const float Damage = HordeZombie::StrikeDamage.GetValueOnGameThread();
	const float* Last = LastStrike.Find(&Pawn);
	if (Damage <= 0.f || (Last && Now - *Last < 0.85f))
	{
		return;
	}
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Pawn);
	if (!ASC)
	{
		return;
	}
	const TSubclassOf<UGameplayEffect> Effect = ULyraAssetManager::GetSubclass(ULyraGameData::Get().DamageGameplayEffect_SetByCaller);
	if (Effect)
	{
		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		Context.AddInstigator(&Manager, &Manager);
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Effect, 1.f, Context);
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(LyraGameplayTags::SetByCaller_Damage, Damage);
			LastStrike.Add(&Pawn, Now);
			ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		}
	}
}

void FHordeZombieSimulation::Clear(UWorld& World)
{
	TArray<FMassEntityHandle> Handles;
	for (const auto& Pair : Members)
	{
		if (Replication.IsValid())
		{
			Replication->UnregisterServerEntity(Pair.Key);
		}
		Handles.Add(Pair.Value);
	}
	if (UMassEntitySubsystem* Mass = World.GetSubsystem<UMassEntitySubsystem>(); Mass && !Handles.IsEmpty())
	{
		FMassEntityManager& Entities = Mass->GetMutableEntityManager();
		Handles.RemoveAll([&](FMassEntityHandle Handle) { return !Entities.IsEntityActive(Handle); });
		if (Entities.IsProcessing())
		{
			Entities.Defer().DestroyEntities(MoveTemp(Handles));
		}
		else if (!Handles.IsEmpty())
		{
			Entities.BatchDestroyEntities(Handles);
		}
	}
	Members.Reset();
	LastStrike.Reset();
	SpawnCredit = 0.f;
	LastWave = 0;
}

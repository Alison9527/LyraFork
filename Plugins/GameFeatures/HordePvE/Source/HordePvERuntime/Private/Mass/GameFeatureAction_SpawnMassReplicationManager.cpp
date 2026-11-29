// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/GameFeatureAction_SpawnMassReplicationManager.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Mass/MassReplicationManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameFeatureAction_SpawnMassReplicationManager)

void UGameFeatureAction_SpawnMassReplicationManager::OnGameFeatureActivating(FGameFeatureActivatingContext& Context)
{
	GameInstanceStartHandles.FindOrAdd(Context) = FWorldDelegates::OnStartGameInstance.AddUObject(
		this, &UGameFeatureAction_SpawnMassReplicationManager::HandleGameInstanceStart,
		FGameFeatureStateChangeContext(Context));

	for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
	{
		if (Context.ShouldApplyToWorldContext(WorldContext))
		{
			AddToWorld(WorldContext, Context);
		}
	}
}

void UGameFeatureAction_SpawnMassReplicationManager::OnGameFeatureDeactivating(FGameFeatureDeactivatingContext& Context)
{
	if (FDelegateHandle* FoundHandle = GameInstanceStartHandles.Find(Context))
	{
		FWorldDelegates::OnStartGameInstance.Remove(*FoundHandle);
	}
	GameInstanceStartHandles.Remove(Context);
}

void UGameFeatureAction_SpawnMassReplicationManager::HandleGameInstanceStart(UGameInstance* GameInstance, FGameFeatureStateChangeContext ChangeContext)
{
	if (GameInstance)
	{
		if (FWorldContext* WorldContext = GameInstance->GetWorldContext())
		{
			if (ChangeContext.ShouldApplyToWorldContext(*WorldContext))
			{
				AddToWorld(*WorldContext, ChangeContext);
			}
		}
	}
}

void UGameFeatureAction_SpawnMassReplicationManager::AddToWorld(const FWorldContext& WorldContext, const FGameFeatureStateChangeContext& ChangeContext)
{
	UWorld* World = WorldContext.World();
	if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_Client)
	{
		return;
	}

	if (AMassReplicationManager::Get(World))
	{
		return; // 全图单例
	}

	UClass* ClassToSpawn = ManagerClass.IsNull() ? AMassReplicationManager::StaticClass() : ManagerClass.LoadSynchronous();
	if (!ClassToSpawn)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	World->SpawnActor<AMassReplicationManager>(ClassToSpawn, Params);
}

// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/HordeMassReplicationTypes.h"

#include "Mass/MassReplicationManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeMassReplicationTypes)

void FHordeReplicatedMassItem::PreReplicatedRemove(const FHordeReplicatedMassArray& InArraySerializer)
{
	if (AMassReplicationManager* Owner = InArraySerializer.OwnerManager.Get())
	{
		Owner->OnClientEntityRemoved(NetID);
	}
}

void FHordeReplicatedMassItem::PostReplicatedAdd(const FHordeReplicatedMassArray& InArraySerializer)
{
	if (AMassReplicationManager* Owner = InArraySerializer.OwnerManager.Get())
	{
		Owner->OnClientEntityAdded(*this);
	}
}

void FHordeReplicatedMassItem::PostReplicatedChange(const FHordeReplicatedMassArray& InArraySerializer)
{
	if (AMassReplicationManager* Owner = InArraySerializer.OwnerManager.Get())
	{
		Owner->OnClientEntityChanged(*this);
	}
}

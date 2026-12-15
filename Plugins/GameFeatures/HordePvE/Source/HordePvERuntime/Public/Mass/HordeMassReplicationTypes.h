// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Net/Serialization/FastArraySerializer.h"

#include "HordeMassFragments.h"
#include "HordeMassReplicationTypes.generated.h"

class AMassReplicationManager;
struct FHordeReplicatedMassArray;

/**
 * 单条 Mass 实体的网络复制数据。
 * 量化坐标 + 1 Byte 偏航 + 1 Byte 血量百分比，净载荷约 12 Bytes。
 */
USTRUCT()
struct HORDEPVERUNTIME_API FHordeReplicatedMassItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NetID = 0;

	UPROPERTY()
	bool bZombie = false;

	UPROPERTY()
	EHordeEnemyType EnemyType = EHordeEnemyType::Swarmer;

	/** 量化坐标，0.1cm 精度 */
	UPROPERTY()
	FVector_NetQuantize10 Position = FVector_NetQuantize10::ZeroVector;

	/** 压缩偏航角，1 Byte 表达 0~360 度 */
	UPROPERTY()
	uint8 CompressedYaw = 0;

	UPROPERTY()
	EHordeAIActionState ActionState = EHordeAIActionState::Chase;

	/** 血量百分比量化：0~255 对应 0%~100% */
	UPROPERTY()
	uint8 HealthQuantized = 255;

	//~FFastArraySerializerItem callbacks
	void PreReplicatedRemove(const FHordeReplicatedMassArray& InArraySerializer);
	void PostReplicatedAdd(const FHordeReplicatedMassArray& InArraySerializer);
	void PostReplicatedChange(const FHordeReplicatedMassArray& InArraySerializer);
	//~End of FFastArraySerializerItem callbacks
};

/** 快速数组复制容器 */
USTRUCT()
struct HORDEPVERUNTIME_API FHordeReplicatedMassArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FHordeReplicatedMassItem> Items;

	/** 持有外部管理器指针，供 Item 回调驱动客户端表现层 */
	UPROPERTY(NotReplicated)
	TObjectPtr<AMassReplicationManager> OwnerManager = nullptr;

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FHordeReplicatedMassItem, FHordeReplicatedMassArray>(
			Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FHordeReplicatedMassArray> : public TStructOpsTypeTraitsBase2<FHordeReplicatedMassArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};

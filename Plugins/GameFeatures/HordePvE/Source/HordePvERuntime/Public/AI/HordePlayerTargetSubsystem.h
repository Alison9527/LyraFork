// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassSubsystemBase.h"
#include "Mass/ExternalSubsystemTraits.h"

#include "HordePlayerTargetSubsystem.generated.h"

/**
 * 服务端每帧缓存的玩家位置提供者。
 * 避免每个 Mass 怪物实体各自遍历 PlayerController / Pawn。
 */
UCLASS()
class HORDEPVERUNTIME_API UHordePlayerTargetSubsystem : public UMassTickableSubsystemBase
{
	GENERATED_BODY()

protected:
	//~ UMassTickableSubsystemBase interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	//~ End of UMassTickableSubsystemBase interface

public:
	//~ UTickableWorldSubsystem interface
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	//~ End of UTickableWorldSubsystem interface

	/** 当前缓存的玩家数量（服务端） */
	int32 GetPlayerCount() const { return PlayerLocations.Num(); }

	/** 在 MaxDistance 内查找离 From 最近的玩家（二维距离），返回 false 表示没有目标 */
	bool FindNearestPlayer(const FVector& From, float MaxDistance, FVector& OutLocation) const;

	/** 玩家位置缓存刷新间隔（秒） */
	UPROPERTY(EditAnywhere, Category = "Horde|Targets", meta = (ClampMin = "0.05"))
	float RefreshInterval = 0.1f;

private:
	void RefreshPlayerLocations();

	/** 缓存的服务端玩家位置 */
	TArray<FVector> PlayerLocations;

	float TimeSinceRefresh = 0.0f;
};

/**
 * 该 Subsystem 内部是带写操作的 TArray 缓存，没有加锁；
 * 保持 GameThreadOnly，避免 Mass 在任意工作线程读取它。
 */
template<>
struct TMassExternalSubsystemTraits<UHordePlayerTargetSubsystem>
{
	enum
	{
		GameThreadOnly = true,
		ThreadSafeWrite = false,
	};
};

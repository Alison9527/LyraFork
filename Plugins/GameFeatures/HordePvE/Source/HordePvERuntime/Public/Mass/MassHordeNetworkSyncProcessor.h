// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"

#include "MassHordeNetworkSyncProcessor.generated.h"

/** 服务端 Mass 同步处理器：按玩家视距计算 LOD 频率并写入单例复制管理器 */
UCLASS()
class HORDEPVERUNTIME_API UMassHordeNetworkSyncProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UMassHordeNetworkSyncProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};

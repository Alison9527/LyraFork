// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "HordeMassTestSpawner.generated.h"

class UMassEntityConfigAsset;

/**
 * 测试用生成器：BeginPlay 时在自身位置生成 N 个 Mass 怪物实体。
 * 用于“先只生成 1 个怪物验证移动方向”的最小闭环。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeMassTestSpawner : public AActor
{
	GENERATED_BODY()

public:
	AHordeMassTestSpawner();

	/** 怪物实体配置资产（MassEntityConfigAsset） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Horde|Test Spawn")
	TSoftObjectPtr<UMassEntityConfigAsset> EntityConfig;

	/** 生成数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Horde|Test Spawn", meta = (ClampMin = "1", ClampMax = "200"))
	int32 Count = 1;

	/** 多个时在水平面随机散布的半径 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Horde|Test Spawn")
	float SpawnRadius = 100.0f;

	/** BeginPlay 时自动生成（仅服务端/Standalone） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Horde|Test Spawn")
	bool bSpawnOnBeginPlay = true;

protected:
	virtual void BeginPlay() override;

public:
	/** 立即按当前配置生成怪物，返回实际生成数量 */
	UFUNCTION(BlueprintCallable, Category = "Horde|Test Spawn")
	int32 SpawnHorde();
};

// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "HordeMassTestSpawner.generated.h"

class UMassEntityConfigAsset;
class FHordeZombieSimulation;

/**
 * Expanse 波次生成器。关闭尸群模式时仍可使用原来的 EntityConfig 测试路径。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeMassTestSpawner : public AActor
{
	GENERATED_BODY()

public:
	AHordeMassTestSpawner();

	/** Only active on L_Expanse_Horde. Uses the existing level instance. */
	UPROPERTY(EditAnywhere, Category = "Horde|Zombie Waves")
	bool bUseZombieWaves = true;

	/** Desired simultaneous population of each wave, including lingering corpses. */
	UPROPERTY(EditAnywhere, Category = "Horde|Zombie Waves")
	TArray<int32> WavePopulations;

	UPROPERTY(EditAnywhere, Category = "Horde|Zombie Waves", meta=(ClampMin="1", ClampMax="500"))
	int32 SpawnPerSecond = 100;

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
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	TSharedPtr<FHordeZombieSimulation> ZombieSimulation;

public:
	/** 立即按当前配置生成怪物，返回实际生成数量 */
	UFUNCTION(BlueprintCallable, Category = "Horde|Test Spawn")
	int32 SpawnHorde();
};

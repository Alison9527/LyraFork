// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFeatureAction.h"
#include "GameFeaturesSubsystem.h"

#include "GameFeatureAction_SpawnMassReplicationManager.generated.h"

class AMassReplicationManager;
class UGameInstance;
struct FWorldContext;

/**
 * 在 GameFeature 激活时于服务端生成唯一的 AMassReplicationManager。
 * 直接继承引擎的 UGameFeatureAction：LyraGame 里的 UGameFeatureAction_WorldActionBase
 * 没有导出宏，跨模块继承会链接失败。
 */
UCLASS(BlueprintType, EditInlineNew, meta = (DisplayName = "Spawn Mass Replication Manager"))
class HORDEPVERUNTIME_API UGameFeatureAction_SpawnMassReplicationManager : public UGameFeatureAction
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Horde|Mass")
	TSoftClassPtr<AMassReplicationManager> ManagerClass;

	//~UGameFeatureAction interface
	virtual void OnGameFeatureActivating(FGameFeatureActivatingContext& Context) override;
	virtual void OnGameFeatureDeactivating(FGameFeatureDeactivatingContext& Context) override;
	//~End of UGameFeatureAction interface

private:
	void HandleGameInstanceStart(UGameInstance* GameInstance, FGameFeatureStateChangeContext ChangeContext);
	void AddToWorld(const FWorldContext& WorldContext, const FGameFeatureStateChangeContext& ChangeContext);

	TMap<FGameFeatureStateChangeContext, FDelegateHandle> GameInstanceStartHandles;
};

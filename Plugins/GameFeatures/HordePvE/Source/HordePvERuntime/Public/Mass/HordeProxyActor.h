// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Mass/HordeMassFragments.h"
#include "HordeProxyActor.generated.h"

class UStaticMeshComponent;

/**
 * 客户端近距离"升维"用的高模代理。
 * 由 AMassReplicationManager 的 LRU 对象池持有，不参与网络复制。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeProxyActor : public AActor
{
	GENERATED_BODY()

public:
	AHordeProxyActor();

	/** 用最新复制数据更新代理外观 */
	void ApplyVisual(EHordeEnemyType EnemyType, EHordeAIActionState ActionState, const FVector& Location, float Yaw);

	/** 对象池状态：true 表示当前被某个 NetID 占用 */
	void SetPoolActive(bool bInPoolActive) { bPoolActive = bInPoolActive; }
	bool IsPoolActive() const { return bPoolActive; }

	UPROPERTY(VisibleAnywhere, Category = "Horde|Representation")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

private:
	bool bPoolActive = false;
};

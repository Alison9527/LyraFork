// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "Mass/HordeMassFragments.h"
#include "HordeProxyActor.generated.h"

class UAnimInstance;
class UAnimationAsset;
class USkeletalMesh;
class USkeletalMeshComponent;

/**
 * 客户端近距离"升维"用的高模怪物代理。
 * 由 AMassReplicationManager 的对象池持有，不参与网络复制。
 *
 * 默认借用 Lyra 自带的 Manny 骨骼网格 + Unarmed 跑步/待机循环动画，
 * 用来替换 MassDebugVisualizationTrait 画出来的调试三角形（Cone）。
 * 正式怪物模型请派生蓝图子类覆盖 MonsterMesh / ChaseAnimation /
 * IdleAnimation / AnimClass，再通过 AMassReplicationManager.ProxyActorClass 指定。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeProxyActor : public AActor
{
	GENERATED_BODY()

public:
	AHordeProxyActor();

	/** 用最新复制数据更新代理外观 */
	void ApplyVisual(EHordeEnemyType EnemyType, EHordeAIActionState ActionState, const FVector& Location, float Yaw);

	/** 对象池状态：true 表示当前被某个 NetID 占用；回收时重置死亡表现 */
	void SetPoolActive(bool bInPoolActive)
	{
		bPoolActive = bInPoolActive;
		if (!bInPoolActive)
		{
			bDeathVisualApplied = false;
			CurrentAnimation = nullptr;
		}
	}
	bool IsPoolActive() const { return bPoolActive; }

	/** 高模骨骼网格组件，同时作为根组件 */
	UPROPERTY(VisibleAnywhere, Category = "Horde|Representation")
	TObjectPtr<USkeletalMeshComponent> MonsterMeshComponent;

protected:
	/** 怪物骨骼网格。默认是 Manny，蓝图子类可换成真正的怪物模型。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<USkeletalMesh> MonsterMesh;

	/** 追击/攻击时循环播放的动画（单节点模式）。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<UAnimationAsset> ChaseAnimation;

	/** 待机/被控时循环播放的动画。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<UAnimationAsset> IdleAnimation;

	/** 死亡时播放一次（不循环）。留空则直接停止动画，保持最后一帧姿势。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TObjectPtr<UAnimationAsset> DeathAnimation;

	/**
	 * 可选动画蓝图。设置后忽略上面的单节点动画。
	 * 注意：Lyra 的 ABP_Mannequin_Base 依赖 ACharacter / CharacterMovement，
	 * 不能直接挂到本 Actor 上，请使用不依赖 Pawn 的简化 ABP。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	TSubclassOf<UAnimInstance> AnimClass;

	/** 模型相对根节点偏移。Mass 的 Transform 落在 NavMesh 表面，Manny 原点在脚底，故默认 0。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	FVector MeshRelativeLocation = FVector::ZeroVector;

	/** 模型局部朝向 +Y，旋转 -90 度后与 Mass 的 +X 前进方向一致。换模型时按需调整。 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation")
	float MeshRelativeYaw = -90.0f;

	/** 循环动画播放速率 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Representation", meta = (ClampMin = "0.1", ClampMax = "4.0"))
	float AnimationPlayRate = 1.0f;

private:
	/** 首次显示时才初始化网格与动画，对象池里隐藏的代理不做无用功 */
	void EnsureMeshInitialized();

	/** 只在动画或速率变化时重新播放，避免每帧重置动作 */
	void SetLoopingAnimation(UAnimationAsset* NewAnimation, float PlayRate);

	/**
	 * 供简化动画蓝图读取的当前动作状态。
	 * ABP 里用 GetOwningActor -> Cast 到本类（或蓝图子类）读取，
	 * 不依赖 ACharacter / CharacterMovement。
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Horde|Representation", meta = (AllowPrivateAccess = "true"))
	EHordeAIActionState VisualActionState = EHordeAIActionState::Idle;

	bool bPoolActive = false;
	bool bMeshInitialized = false;
	bool bDeathVisualApplied = false;

	UPROPERTY(Transient)
	TObjectPtr<UAnimationAsset> CurrentAnimation = nullptr;

	float CurrentPlayRate = 1.0f;
};

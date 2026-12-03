// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/HordeProxyActor.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeProxyActor)

namespace
{
	// 默认借用 Lyra 项目自带的 Manny 与 Unarmed 循环动画作为"怪物模型"占位，
	// 便于在编辑器里直接验证 Mass 实体追击。正式模型由蓝图子类覆盖。
	static const TCHAR* DefaultMonsterMeshPath = TEXT("SkeletalMesh'/Game/Characters/Heroes/Mannequin/Meshes/SKM_Manny.SKM_Manny'");
	static const TCHAR* DefaultChaseAnimPath = TEXT("AnimSequence'/Game/Characters/Heroes/Mannequin/Animations/Locomotion/Unarmed/MM_Unarmed_Jog_Fwd.MM_Unarmed_Jog_Fwd'");
	static const TCHAR* DefaultIdleAnimPath = TEXT("AnimSequence'/Game/Characters/Heroes/Mannequin/Animations/Locomotion/Unarmed/MM_Unarmed_Idle_Ready.MM_Unarmed_Idle_Ready'");
}

AHordeProxyActor::AHordeProxyActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	MonsterMeshComponent = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("MonsterMeshComponent"));
	SetRootComponent(MonsterMeshComponent);
	MonsterMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MonsterMeshComponent->SetRelativeLocation(MeshRelativeLocation);
	MonsterMeshComponent->SetRelativeRotation(FRotator(0.0f, MeshRelativeYaw, 0.0f));

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshFinder(DefaultMonsterMeshPath);
	static ConstructorHelpers::FObjectFinder<UAnimationAsset> ChaseAnimFinder(DefaultChaseAnimPath);
	static ConstructorHelpers::FObjectFinder<UAnimationAsset> IdleAnimFinder(DefaultIdleAnimPath);

	if (MeshFinder.Succeeded())
	{
		MonsterMesh = MeshFinder.Object;
	}
	if (ChaseAnimFinder.Succeeded())
	{
		ChaseAnimation = ChaseAnimFinder.Object;
	}
	if (IdleAnimFinder.Succeeded())
	{
		IdleAnimation = IdleAnimFinder.Object;
	}
}

void AHordeProxyActor::EnsureMeshInitialized()
{
	if (bMeshInitialized || !MonsterMeshComponent)
	{
		return;
	}
	bMeshInitialized = true;

	MonsterMeshComponent->SetRelativeLocation(MeshRelativeLocation);
	MonsterMeshComponent->SetRelativeRotation(FRotator(0.0f, MeshRelativeYaw, 0.0f));

	if (MonsterMesh)
	{
		MonsterMeshComponent->SetSkeletalMesh(MonsterMesh);
	}

	if (AnimClass)
	{
		MonsterMeshComponent->SetAnimInstanceClass(AnimClass.Get());
		MonsterMeshComponent->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	}
	else
	{
		MonsterMeshComponent->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		SetLoopingAnimation(ChaseAnimation.Get(), AnimationPlayRate);
	}
}

void AHordeProxyActor::SetLoopingAnimation(UAnimationAsset* NewAnimation, float PlayRate)
{
	if (!MonsterMeshComponent || !NewAnimation)
	{
		return;
	}
	if (CurrentAnimation == NewAnimation && FMath::IsNearlyEqual(CurrentPlayRate, PlayRate))
	{
		return;
	}

	CurrentAnimation = NewAnimation;
	CurrentPlayRate = PlayRate;
	MonsterMeshComponent->PlayAnimation(NewAnimation, true);
	MonsterMeshComponent->SetPlayRate(PlayRate);
}

void AHordeProxyActor::ApplyVisual(EHordeEnemyType EnemyType, EHordeAIActionState ActionState, const FVector& Location, float Yaw)
{
	SetActorLocation(Location);
	SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
	VisualActionState = ActionState;

	EnsureMeshInitialized();

	if (!MonsterMeshComponent)
	{
		return;
	}

	// 死亡：只播放一次死亡动画（或定格），之后不再切换循环动画，
	// 直到 CorpseLifetime 结束由 FastArray 移除、代理回池时重置。
	if (ActionState == EHordeAIActionState::Dead)
	{
		if (!bDeathVisualApplied)
		{
			bDeathVisualApplied = true;
			if (DeathAnimation)
			{
				MonsterMeshComponent->PlayAnimation(DeathAnimation.Get(), false);
				MonsterMeshComponent->SetPlayRate(AnimationPlayRate);
				CurrentAnimation = DeathAnimation.Get();
			}
			else
			{
				MonsterMeshComponent->Stop();
				CurrentAnimation = nullptr;
			}
			MonsterMeshComponent->SetCustomPrimitiveDataFloat(0, 2.0f);
		}
		return;
	}

	bDeathVisualApplied = false;

	// 追击/攻击播放跑步，待机/瘫痪播放站立；只在状态切换时重播，避免每帧重置动作。
	if (!AnimClass)
	{
		const bool bMoving = ActionState == EHordeAIActionState::Chase
			|| ActionState == EHordeAIActionState::AttackWindup
			|| ActionState == EHordeAIActionState::Attacking;
		SetLoopingAnimation(bMoving ? ChaseAnimation.Get() : IdleAnimation.Get(), AnimationPlayRate);
	}

	// 保留给材质 / 动画蓝图读取的状态参数（攻击前摇与攻击中为 1，死亡为 2）
	MonsterMeshComponent->SetCustomPrimitiveDataFloat(0,
		(ActionState == EHordeAIActionState::AttackWindup
			|| ActionState == EHordeAIActionState::Attacking) ? 1.0f : 0.0f);
}

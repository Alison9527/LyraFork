// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/HordeProxyActor.h"

#include "Components/StaticMeshComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeProxyActor)

AHordeProxyActor::AHordeProxyActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	SetRootComponent(BodyMesh);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AHordeProxyActor::ApplyVisual(EHordeEnemyType EnemyType, EHordeAIActionState ActionState, const FVector& Location, float Yaw)
{
	SetActorLocation(Location);
	SetActorRotation(FRotator(0.0f, Yaw, 0.0f));

	// 具体网格与动画由蓝图/子类按 EnemyType 指定；
	// 这里只把状态暴露出来，供动画蓝图或 VAT 参数读取。
	if (BodyMesh)
	{
		const float AttackPose = (ActionState == EHordeAIActionState::AttackWindup
			|| ActionState == EHordeAIActionState::Attacking) ? 1.0f : 0.0f;
		BodyMesh->SetCustomPrimitiveDataFloat(0, AttackPose);
	}
}

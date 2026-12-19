// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Mass/HordeMassFragments.h"
#include "HordeZombieVisuals.generated.h"

class UAnimSequence;
class UCapsuleComponent;
class USkeletalMesh;
class USkeletalMeshComponent;

/** Client-only presentation for the replication manager. All entities share a handful of animated poses. */
UCLASS()
class UHordeZombieVisuals : public UActorComponent
{
	GENERATED_BODY()

public:
	UHordeZombieVisuals();

	void ShowZombie(int32 NetID, const FVector& Feet, float Yaw, EHordeAIActionState State, float HealthRatio, float DistanceSquared);
	void HideZombie(int32 NetID);
	/** Call once after submitting all interpolated transforms, including when the list becomes empty. */
	void FinishFrame();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FVisual
	{
		FVector Feet = FVector::ZeroVector;
		double DeathStart = 0.0;
		double HitStart = -1.0;
		float HealthRatio = 1.f;
		float Yaw = 0.0f;
		float DistanceSquared = 0.0f;
		float Priority = 0.0f;
		int32 NetID = 0;
		int32 MeshIndex = INDEX_NONE;
		EHordeAIActionState State = EHordeAIActionState::Idle;
		bool bSubmitted = false;
		bool bSelected = false;
	};

	USkeletalMeshComponent* CreateMesh(bool bLeader);
	UCapsuleComponent* CreateHitCapsule();
	void CreateLeaders();
	void ReleaseMesh(FVisual& Visual);
	void UpdateMesh(FVisual& Visual, double Now);

	// Hard references keep the mesh, its material and the matching UE5 clips together for cooking.
	UPROPERTY()
	TObjectPtr<USkeletalMesh> ZombieMesh;

	UPROPERTY()
	TObjectPtr<UAnimSequence> Run;

	UPROPERTY()
	TObjectPtr<UAnimSequence> AlternateRun;

	UPROPERTY()
	TObjectPtr<UAnimSequence> Idle;

	UPROPERTY()
	TObjectPtr<UAnimSequence> Attack;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> Leaders;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> Meshes;

	// One query shape per pooled mesh slot. Hidden slots and corpses never block hits.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UCapsuleComponent>> HitCapsules;

	TArray<int32> FreeMeshIndices;
	TMap<int32, FVisual> Visuals;
	TArray<FVisual*> Candidates;
};

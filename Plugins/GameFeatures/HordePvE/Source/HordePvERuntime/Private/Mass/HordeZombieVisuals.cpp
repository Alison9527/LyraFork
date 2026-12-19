// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/HordeZombieVisuals.h"

#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ConvexVolume.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Physics/LyraCollisionChannels.h"
#include "SceneView.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeZombieVisuals)

namespace HordeZombieVisuals
{
	static TAutoConsoleVariable<int32> MaxVisible(
		TEXT("horde.Zombie.MaxVisible"), 320,
		TEXT("Maximum rendered zombies per client. The Mass simulation is unaffected. Set to 0 to hide all."));
	static TAutoConsoleVariable<int32> ShowStats(
		TEXT("horde.Zombie.Stats"), 1, TEXT("Display living zombies and the number of submitted meshes."));

	constexpr int32 NewMeshesPerFrame = 32;
	constexpr float HitHalfHeight = 88.f;
	constexpr float HitRadius = 34.f;
	constexpr int32 RunPoseCount = 4;
	constexpr int32 IdlePose = RunPoseCount;
	constexpr int32 AttackPose = IdlePose + 1;
}

UHordeZombieVisuals::UHordeZombieVisuals()
{
	PrimaryComponentTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(
		TEXT("/Game/Zombie/Meshes/UE5/SK_Zombie_UE5.SK_Zombie_UE5"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> RunAsset(
		TEXT("/Game/Zombie/Animations/Unreal5/Anim_Zombie_Run_UE5.Anim_Zombie_Run_UE5"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> AlternateRunAsset(
		TEXT("/Game/Zombie/Animations/Unreal5/Anim_Zombie_Run_B_UE5.Anim_Zombie_Run_B_UE5"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> IdleAsset(
		TEXT("/Game/Zombie/Animations/Unreal5/Anim_Zombie_Idle_UE5.Anim_Zombie_Idle_UE5"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> AttackAsset(
		TEXT("/Game/Zombie/Animations/Unreal5/Anim_Zombie_Attack_UE5.Anim_Zombie_Attack_UE5"));
	ZombieMesh = MeshAsset.Object;
	Run = RunAsset.Object;
	AlternateRun = AlternateRunAsset.Object;
	Idle = IdleAsset.Object;
	Attack = AttackAsset.Object;
}

void UHordeZombieVisuals::ShowZombie(int32 NetID, const FVector& Feet, float Yaw, EHordeAIActionState State,
	float HealthRatio, float DistanceSquared)
{
	FVisual& Visual = Visuals.FindOrAdd(NetID);
	if (State == EHordeAIActionState::Dead && Visual.State != State)
	{
		Visual.DeathStart = GetWorld()->GetTimeSeconds();
	}
	else if (HealthRatio < Visual.HealthRatio && Visual.MeshIndex != INDEX_NONE)
	{
		Visual.HitStart = GetWorld()->GetTimeSeconds();
	}
	Visual.HealthRatio = HealthRatio;
	Visual.NetID = NetID;
	Visual.Feet = Feet;
	Visual.Yaw = Yaw;
	Visual.State = State;
	Visual.DistanceSquared = DistanceSquared;
	Visual.bSubmitted = true;
}

void UHordeZombieVisuals::HideZombie(int32 NetID)
{
	if (FVisual* Visual = Visuals.Find(NetID))
	{
		ReleaseMesh(*Visual);
		Visuals.Remove(NetID);
		if (Visuals.IsEmpty())
		{
			// An empty manager skips its interpolation pass, so FinishFrame won't be called.
			for (USkeletalMeshComponent* Leader : Leaders)
			{
				Leader->SetComponentTickEnabled(false);
			}
		}
	}
}

void UHordeZombieVisuals::FinishFrame()
{
	using namespace HordeZombieVisuals;
	if (Visuals.IsEmpty() || !ZombieMesh || !Run || !AlternateRun || !Idle || !Attack || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// Build the actual local view frusta once, including split-screen and non-default camera FOVs.
	TArray<FConvexVolume, TInlineAllocator<2>> Views;
	if (UGameInstance* Game = GetWorld()->GetGameInstance())
	{
		for (const ULocalPlayer* Player : Game->GetLocalPlayers())
		{
			FViewport* Viewport = Player && Player->ViewportClient ? Player->ViewportClient->GetGameViewport() : nullptr;
			FSceneViewProjectionData Projection;
			if (Viewport && Player->GetProjectionData(Viewport, Projection))
			{
				GetViewFrustumBounds(Views.AddDefaulted_GetRef(), Projection.ComputeViewProjectionMatrix(), true);
			}
		}
	}

	for (auto& Pair : Visuals)
	{
		FVisual& Visual = Pair.Value;
		Visual.bSelected = false;
		if (!Visual.bSubmitted)
		{
			continue;
		}
		Visual.bSubmitted = false;
		const FVector Center = Visual.Feet + FVector(0, 0, 90);
		if (!Views.IsEmpty() && !Views.ContainsByPredicate([&Center](const FConvexVolume& View)
			{ return View.IntersectSphere(Center, 210.0f); }))
		{
			continue;
		}

		// A small preference for existing meshes prevents constant swaps at the budget boundary.
		Visual.Priority = Visual.DistanceSquared * (Visual.MeshIndex == INDEX_NONE ? 1.0f : 0.9f);
		Candidates.Add(&Visual);
	}

	const int32 Budget = FMath::Clamp(MaxVisible.GetValueOnGameThread(), 0, Meshes.Num() + NewMeshesPerFrame);
	const int32 Count = FMath::Min(Budget, Candidates.Num());
	if (GEngine && ShowStats.GetValueOnGameThread() != 0)
	{
		int32 Alive = 0;
		for (const auto& Pair : Visuals)
		{
			Alive += Pair.Value.State != EHordeAIActionState::Dead ? 1 : 0;
		}
		GEngine->AddOnScreenDebugMessage(0x5A4F4D42, 0.f, FColor(255, 174, 76),
			FString::Printf(TEXT("[Horde] Zombies alive: %d  |  Meshes in view: %d"), Alive, Count), false);
	}
	if (Count > 0 && Count < Candidates.Num())
	{
		Candidates.Sort([](const FVisual& A, const FVisual& B)
		{
			return A.Priority == B.Priority ? A.NetID < B.NetID : A.Priority < B.Priority;
		});
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Candidates[Index]->bSelected = true;
	}
	// Return culled slots before assigning replacements so turning the camera cannot grow the pool.
	for (auto& Pair : Visuals)
	{
		if (!Pair.Value.bSelected)
		{
			ReleaseMesh(Pair.Value);
		}
	}
	if (Count > 0 && Leaders.IsEmpty())
	{
		CreateLeaders();
	}
	for (USkeletalMeshComponent* Leader : Leaders)
	{
		Leader->SetComponentTickEnabled(Count > 0);
	}
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		UpdateMesh(*Candidates[Index], Now);
	}
	Candidates.Reset();
}

USkeletalMeshComponent* UHordeZombieVisuals::CreateMesh(bool bLeader)
{
	USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(GetOwner(), NAME_None, RF_Transient);
	Mesh->SetupAttachment(GetOwner()->GetRootComponent());
	Mesh->SetAbsolute(true, true, true);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCastShadow(false);
	Mesh->SetVisibleInRayTracing(false);
	Mesh->SetHiddenInGame(true);
	Mesh->bComponentUseFixedSkelBounds = true;
	Mesh->bUseBoundsFromLeaderPoseComponent = false;
	Mesh->bIgnoreLeaderPoseComponentLOD = true;
	Mesh->SetSkeletalMesh(ZombieMesh);
	if (bLeader)
	{
		Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		Mesh->SetForcedLOD(1);
	}
	Mesh->RegisterComponent();
	Mesh->SetComponentTickEnabled(bLeader);
	return Mesh;
}

UCapsuleComponent* UHordeZombieVisuals::CreateHitCapsule()
{
	UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(GetOwner(), NAME_None, RF_Transient);
	Capsule->SetupAttachment(GetOwner()->GetRootComponent());
	Capsule->SetAbsolute(true, true, true);
	Capsule->InitCapsuleSize(HordeZombieVisuals::HitRadius, HordeZombieVisuals::HitHalfHeight);
	Capsule->SetCanEverAffectNavigation(false);
	Capsule->SetGenerateOverlapEvents(false);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(Lyra_TraceChannel_Weapon, ECR_Block);
	Capsule->SetCollisionResponseToChannel(Lyra_TraceChannel_Weapon_Capsule, ECR_Block);
	Capsule->RegisterComponent();
	return Capsule;
}

void UHordeZombieVisuals::CreateLeaders()
{
	using namespace HordeZombieVisuals;
	for (int32 Index = 0; Index <= AttackPose; ++Index)
	{
		USkeletalMeshComponent* Leader = CreateMesh(true);
		Leaders.Add(Leader);
		UAnimSequence* Clip = (Index % 2 == 0) ? Run.Get() : AlternateRun.Get();
		if (Index == IdlePose)
		{
			Clip = Idle;
		}
		else if (Index == AttackPose)
		{
			Clip = Attack;
		}
		Leader->PlayAnimation(Clip, true);
		if (Index < RunPoseCount)
		{
			Leader->SetPosition(Clip->GetPlayLength() * Index / RunPoseCount, false);
		}
	}
}

void UHordeZombieVisuals::ReleaseMesh(FVisual& Visual)
{
	if (Visual.MeshIndex != INDEX_NONE)
	{
		USkeletalMeshComponent* Mesh = Meshes[Visual.MeshIndex];
		HitCapsules[Visual.MeshIndex]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetHiddenInGame(true);
		Mesh->SetLeaderPoseComponent(nullptr);
		FreeMeshIndices.Add(Visual.MeshIndex);
		Visual.MeshIndex = INDEX_NONE;
	}
}

void UHordeZombieVisuals::UpdateMesh(FVisual& Visual, double Now)
{
	using namespace HordeZombieVisuals;
	if (Visual.MeshIndex == INDEX_NONE)
	{
		if (FreeMeshIndices.IsEmpty())
		{
			Visual.MeshIndex = Meshes.Add(CreateMesh(false));
			HitCapsules.Add(CreateHitCapsule());
		}
		else
		{
			Visual.MeshIndex = FreeMeshIndices.Pop(EAllowShrinking::No);
		}
		// Chaos copies InstanceBodyIndex to FHitResult::Item. GAS serializes Item
		// along with the manager actor, so a recycled slot cannot redirect a hit.
		HitCapsules[Visual.MeshIndex]->BodyInstance.InstanceBodyIndex = Visual.NetID;
	}
	UCapsuleComponent* Capsule = HitCapsules[Visual.MeshIndex];
	if (Visual.State == EHordeAIActionState::Dead)
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	else
	{
		Capsule->SetWorldLocation(Visual.Feet + FVector(0., 0., HitHalfHeight), false, nullptr, ETeleportType::TeleportPhysics);
		if (Capsule->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
		{
			Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		}
	}
	USkeletalMeshComponent* Mesh = Meshes[Visual.MeshIndex];
	int32 Pose = IdlePose;
	if (Visual.State == EHordeAIActionState::Chase)
	{
		Pose = static_cast<uint32>(Visual.NetID) % RunPoseCount;
	}
	else if (Visual.State == EHordeAIActionState::Attacking || Visual.State == EHordeAIActionState::AttackWindup)
	{
		Pose = AttackPose;
	}
	USkeletalMeshComponent* Leader = Leaders[Pose];
	if (Mesh->LeaderPoseComponent.Get() != Leader)
	{
		Mesh->SetLeaderPoseComponent(Leader, false, false);
	}

	// The supplied mesh faces +Y, has a foot pivot and ships with no death clip.
	FVector Location = Visual.Feet;
	FQuat Rotation = FRotator(0.0, Visual.Yaw - 90.0, 0.0).Quaternion();
	if (Visual.State == EHordeAIActionState::Dead)
	{
		const double Alpha = FMath::SmoothStep(0.0, 0.45, Now - Visual.DeathStart);
		Rotation *= FQuat(FVector::ForwardVector, UE_DOUBLE_HALF_PI * Alpha);
		Location.Z += 16.0 * Alpha;
	}
	else if (Now - Visual.HitStart < 0.22)
	{
		// Recoil only this follower, keeping the shared pose and the foot pivot intact.
		const double Age = Now - Visual.HitStart;
		const double Recoil = FMath::SmoothStep(0.0, 0.04, Age) * (1.0 - FMath::SmoothStep(0.04, 0.22, Age));
		Rotation *= FQuat(FVector::ForwardVector, FMath::DegreesToRadians(5.0) * Recoil);
	}
	Mesh->SetWorldLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	Mesh->SetCastShadow(Visual.DistanceSquared < FMath::Square(900.0f));
	const int32 LODCount = ZombieMesh->GetLODNum();
	if (LODCount > 1)
	{
		Mesh->SetForcedLOD(Visual.DistanceSquared > FMath::Square(2500.0f) ? LODCount : 0);
	}
	Mesh->SetHiddenInGame(false);
}

void UHordeZombieVisuals::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UCapsuleComponent* Capsule : HitCapsules)
	{
		Capsule->DestroyComponent();
	}
	HitCapsules.Reset();
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		Mesh->DestroyComponent();
	}
	for (USkeletalMeshComponent* Leader : Leaders)
	{
		Leader->DestroyComponent();
	}
	Meshes.Reset();
	Leaders.Reset();
	FreeMeshIndices.Reset();
	Visuals.Reset();
	Candidates.Reset();
	Super::EndPlay(EndPlayReason);
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "Camera/LyraPlayerCameraManager.h"
#include "Async/TaskGraphInterfaces.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/LyraCameraComponent.h"
#include "Camera/LyraUICameraManagerComponent.h"
#include "Weapons/LyraRangedWeaponInstance.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LyraPlayerCameraManager)

class FDebugDisplayInfo;

static FName UICameraComponentName(TEXT("UICamera"));

namespace LyraViewRecoil
{
	static TAutoConsoleVariable<float> Scale(TEXT("lyra.Recoil.Scale"), 1.f,
		TEXT("Local camera recoil multiplier. Set to zero to disable."));
	static TAutoConsoleVariable<int32> Debug(TEXT("lyra.Recoil.Debug"), 0,
		TEXT("Log local camera movement per shot and completion of recovery."));

	// If the player has already corrected part of the kick, don't undo that input on release.
	static double Remaining(double Offset, double LookDelta)
	{
		return Offset * LookDelta < 0.0 ? FMath::Sign(Offset) * FMath::Max(0.0, FMath::Abs(Offset) - FMath::Abs(LookDelta)) : Offset;
	}
}

ALyraPlayerCameraManager::ALyraPlayerCameraManager(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultFOV = LYRA_CAMERA_DEFAULT_FOV;
	ViewPitchMin = LYRA_CAMERA_DEFAULT_PITCH_MIN;
	ViewPitchMax = LYRA_CAMERA_DEFAULT_PITCH_MAX;

	UICamera = CreateDefaultSubobject<ULyraUICameraManagerComponent>(UICameraComponentName);
}

ULyraUICameraManagerComponent* ALyraPlayerCameraManager::GetUICameraComponent() const
{
	return UICamera;
}

void ALyraPlayerCameraManager::AddViewRecoil(const FLyraViewRecoilSettings& Settings, float AimWeight)
{
	APawn* Pawn = PCOwner ? PCOwner->GetPawn() : nullptr;
	const float Scale = FMath::Clamp(LyraViewRecoil::Scale.GetValueOnGameThread(), 0.f, 4.f)
		* FMath::Lerp(1.f, Settings.AimingMultiplier, AimWeight);
	if (!Pawn || Pawn != GetViewTarget() || Scale <= 0.f)
	{
		return;
	}
	if (Recoil.Pawn.Get() != Pawn)
	{
		Recoil = {};
		Recoil.Pawn = Pawn;
	}
	const double Limit = Settings.MaxPitch * Scale;
	Recoil.Pending.X += FMath::Clamp(Settings.PitchPerShot * Scale, 0.0,
		FMath::Max(0.0, Limit - Recoil.Applied.X - Recoil.Pending.X));
	Recoil.Pending.Y += RecoilRandom.FRandRange(-Settings.YawVariation, Settings.YawVariation) * Scale;
	Recoil.Hold = Settings.RecoveryDelay;
	Recoil.RecoverySpeed = FMath::Max(0.1f, Settings.RecoverySpeed);
	if (LyraViewRecoil::Debug.GetValueOnGameThread())
	{
		UE_LOG(LogTemp, Log, TEXT("[ViewRecoil] Shot pitch=%.3f pending=%.3f aim=%.2f"),
			FRotator::NormalizeAxis(PCOwner->GetControlRotation().Pitch), Recoil.Pending.X, AimWeight);
	}
}

void ALyraPlayerCameraManager::ProcessViewRotation(float DeltaTime, FRotator& OutViewRotation, FRotator& OutDeltaRot)
{
	const FRotator BeforeLook = OutViewRotation;
	Super::ProcessViewRotation(DeltaTime, OutViewRotation, OutDeltaRot);
	if (Recoil.Pawn.IsExplicitlyNull())
	{
		return;
	}
	if (!Recoil.Pawn.IsValid() || !PCOwner || PCOwner->GetPawn() != Recoil.Pawn.Get()
		|| GetViewTarget() != Recoil.Pawn.Get() || PCOwner->IsLookInputIgnored() || UICamera->NeedsToUpdateViewTarget())
	{
		Recoil = {};
		return;
	}

	const FRotator LookDelta = (OutViewRotation - BeforeLook).GetNormalized();
	Recoil.Applied.X = LyraViewRecoil::Remaining(Recoil.Applied.X, LookDelta.Pitch);
	Recoil.Applied.Y = LyraViewRecoil::Remaining(Recoil.Applied.Y, LookDelta.Yaw);

	// Exponential response keeps the motion consistent across different frame rates.
	const float RecoverTime = FMath::Max(0.f, DeltaTime - Recoil.Hold);
	Recoil.Hold = FMath::Max(0.f, Recoil.Hold - DeltaTime);
	const FVector2D Rise = Recoil.Pending * (1.0 - FMath::Exp(-60.0 * DeltaTime));
	Recoil.Pending -= Rise;
	const FVector2D Return = Recoil.Applied * (1.0 - FMath::Exp(-Recoil.RecoverySpeed * RecoverTime));
	const bool bSettled = Recoil.Hold <= 0.f && Recoil.Pending.IsNearlyZero(0.001) && Recoil.Applied.IsNearlyZero(0.005);
	const FVector2D Delta = bSettled ? -Recoil.Applied : Rise - Return;

	const FRotator BeforeKick = OutViewRotation;
	OutViewRotation.Pitch += Delta.X;
	OutViewRotation.Yaw += Delta.Y;
	LimitViewPitch(OutViewRotation, ViewPitchMin, ViewPitchMax);
	LimitViewYaw(OutViewRotation, ViewYawMin, ViewYawMax);
	const FRotator Actual = (OutViewRotation - BeforeKick).GetNormalized();
	Recoil.Applied += FVector2D(Actual.Pitch, Actual.Yaw);
	if (bSettled)
	{
		if (LyraViewRecoil::Debug.GetValueOnGameThread())
		{
			UE_LOG(LogTemp, Log, TEXT("[ViewRecoil] Recovered pitch=%.3f yaw=%.3f"),
				FRotator::NormalizeAxis(OutViewRotation.Pitch), FRotator::NormalizeAxis(OutViewRotation.Yaw));
		}
		Recoil = {};
	}
}

void ALyraPlayerCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	// If the UI Camera is looking at something, let it have priority.
	if (UICamera->NeedsToUpdateViewTarget())
	{
		Super::UpdateViewTarget(OutVT, DeltaTime);
		UICamera->UpdateViewTarget(OutVT, DeltaTime);
		return;
	}

	Super::UpdateViewTarget(OutVT, DeltaTime);
}

void ALyraPlayerCameraManager::DisplayDebug(UCanvas* Canvas, const FDebugDisplayInfo& DebugDisplay, float& YL, float& YPos)
{
	check(Canvas);

	FDisplayDebugManager& DisplayDebugManager = Canvas->DisplayDebugManager;

	DisplayDebugManager.SetFont(GEngine->GetSmallFont());
	DisplayDebugManager.SetDrawColor(FColor::Yellow);
	DisplayDebugManager.DrawString(FString::Printf(TEXT("LyraPlayerCameraManager: %s"), *GetNameSafe(this)));

	Super::DisplayDebug(Canvas, DebugDisplay, YL, YPos);

	const APawn* Pawn = (PCOwner ? PCOwner->GetPawn() : nullptr);

	if (const ULyraCameraComponent* CameraComponent = ULyraCameraComponent::FindCameraComponent(Pawn))
	{
		CameraComponent->DrawDebug(Canvas);
	}
}

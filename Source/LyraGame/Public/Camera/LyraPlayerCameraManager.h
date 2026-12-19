// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Camera/PlayerCameraManager.h"

#include "LyraPlayerCameraManager.generated.h"

class FDebugDisplayInfo;
class UCanvas;
class UObject;
struct FLyraViewRecoilSettings;


#define LYRA_CAMERA_DEFAULT_FOV			(80.0f)
#define LYRA_CAMERA_DEFAULT_PITCH_MIN	(-89.0f)
#define LYRA_CAMERA_DEFAULT_PITCH_MAX	(89.0f)

class ULyraUICameraManagerComponent;

/**
 * ALyraPlayerCameraManager
 *
 *	The base player camera manager class used by this project.
 */
UCLASS(notplaceable, MinimalAPI)
class ALyraPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:

	ALyraPlayerCameraManager(const FObjectInitializer& ObjectInitializer);

	ULyraUICameraManagerComponent* GetUICameraComponent() const;
	void AddViewRecoil(const FLyraViewRecoilSettings& Settings, float AimWeight);
	virtual void ProcessViewRotation(float DeltaTime, FRotator& OutViewRotation, FRotator& OutDeltaRot) override;

protected:

	virtual void UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime) override;

	virtual void DisplayDebug(UCanvas* Canvas, const FDebugDisplayInfo& DebugDisplay, float& YL, float& YPos) override;

private:
	// X = pitch, Y = yaw, in degrees. Track only the part the camera actually applied.
	struct FViewRecoil
	{
		TWeakObjectPtr<APawn> Pawn;
		FVector2D Pending = FVector2D::ZeroVector;
		FVector2D Applied = FVector2D::ZeroVector;
		float Hold = 0.f;
		float RecoverySpeed = 0.f;
	};
	FViewRecoil Recoil;
	FRandomStream RecoilRandom{5317};

	/** The UI Camera Component, controls the camera when UI is doing something important that gameplay doesn't get priority over. */
	UPROPERTY(Transient)
	TObjectPtr<ULyraUICameraManagerComponent> UICamera;
};

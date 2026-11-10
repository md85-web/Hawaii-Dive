#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "PhotoJournalSubsystem.h"
#include "PhotoCamera.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;
class UPhotoCameraComponent;

UENUM(BlueprintType)
enum class EPhotoCameraState : uint8
{
    Holstered,   // clipped to the swimmer's chest strap
    Held,        // in a hand; that hand's trigger is the shutter
    Floating     // let go away from the strap: stays where it was released
};

// The underwater camera (EX 16) as a real object in the world: the swimmer grabs it, shoots with it, lets go.
// (The plan calls it AUnderwaterCamera.)
//
// The pawn owns the rules for WHEN to grab (grip near the camera) and tells this actor what happened.
// This actor does the attaching, the viewfinder, and remembers where its strap is:
//   - Released close to the strap -> clips back on.
//   - Released anywhere else      -> floats there (neutral buoyancy).
//   - Floating and the swimmer gets farther than LeashDistance -> returns to the strap (the lanyard).
//
// Viewfinder: a SceneCapture2D renders into a small render target shown on the back screen through a
// dynamic material instance. It's a second render of the scene, so it only runs while held, at
// ViewfinderRefreshHz (not every frame), and freezes on the photo for a moment after each shot.
UCLASS()
class WATERBASIC_API APhotoCamera : public AActor
{
    GENERATED_BODY()

public:
    APhotoCamera();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneComponent> Root;

    // Placeholder body (a small box). Swap the mesh in a Blueprint child for a real camera model.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> Body;

    // The lens: shoots along its +X. Does the in-frame test, scoring, film and feedback.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UPhotoCameraComponent> Lens;

    // Renders what the lens sees into the viewfinder texture. Never every frame (see above).
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneCaptureComponent2D> Capture;

    // The viewfinder screen on the back of the camera, facing the diver
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> Screen;

    // A hand this close (cm, from the camera's centre) can grab it
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera", meta = (ClampMin = "1.0", Units = "cm"))
    float GrabRadius = 25.f;

    // Where the camera sits in the hand, relative to the motion controller
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera")
    FVector HeldOffset = FVector(6.f, 0.f, 0.f);

    // Rotation in the hand. Tweak this if the lens doesn't point where the controller points.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera")
    FRotator HeldRotation = FRotator::ZeroRotator;

    // Let go this close to the strap and it clips back on
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera", meta = (ClampMin = "1.0", Units = "cm"))
    float ReholsterRadius = 20.f;

    // A floating camera returns to the strap once the strap is this far away
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera", meta = (ClampMin = "50.0", Units = "cm"))
    float LeashDistance = 500.f;

    // The strap point (the pawn's CameraHolster component). Call once after spawning.
    void SetHolster(USceneComponent* InHolster);

    // Clip onto the strap now
    UFUNCTION(BlueprintCallable, Category = "Photo Camera")
    void Holster();

    // Is this hand close enough, and allowed? (a hand can't grab a camera strapped to that same hand)
    bool CanBeGrabbedBy(const USceneComponent* Hand) const;

    void Grab(USceneComponent* Hand, EControllerHand HandId);

    // Let go: back onto the strap if near it, otherwise floats where it is
    void Release();

    bool IsHeldBy(const USceneComponent* Hand) const;

    UFUNCTION(BlueprintPure, Category = "Photo Camera")
    EPhotoCameraState GetState() const { return State; }

    UFUNCTION(BlueprintCallable, Category = "Photo Camera")
    FPhotoResult TakePhoto();

    UFUNCTION(BlueprintPure, Category = "Photo Camera")
    UTextureRenderTarget2D* GetViewfinderTexture() const;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    void SetState(EPhotoCameraState NewState);

    // Viewfinder
    void SetupViewfinder();
    void CaptureViewfinder();
    void StartLiveViewfinder();
    void StopLiveViewfinder();

    UFUNCTION()
    void HandleShutter(const FPhotoResult& Result);

    // The capture must not see the camera itself or the hands holding it
    void RefreshCaptureHiding(AActor* Holder);

    EPhotoCameraState State = EPhotoCameraState::Floating;
    TWeakObjectPtr<USceneComponent> HolsterPoint;
    TWeakObjectPtr<USceneComponent> HeldBy;

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> ViewfinderTarget;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> ViewfinderMaterial;

    FTimerHandle LiveTimer;
    FTimerHandle ReviewTimer;
};

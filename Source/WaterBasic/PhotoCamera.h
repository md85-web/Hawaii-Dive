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
class UMaterialInterface;
class UPhotoCameraComponent;
class UTextRenderComponent;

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
// Aiming: a wire "sports frame finder" on top, like real underwater cameras. You look through it and the
// photo is what the frame covers from your eye: no live second render. When your eye isn't behind the frame
// (a hip shot), the photo goes straight down the lens with the settings FOV.
// The back screen shows the last photo. The SceneCapture2D renders once per shot (for the screen and the
// journal); a live preview only runs if ViewfinderRefreshHz > 0 in the settings (default 0).
// Held in the controller's AIM pose when the pawn passes one, so the lens points along the controller ray.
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

    // The wire frame finder above the body. Its centre is the aiming point; its bars are built from the
    // Frame* settings below.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneComponent> FrameFinder;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> FrameTop;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> FrameBottom;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> FrameLeft;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> FrameRight;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> FramePost;

    // Inside size of the frame (width, height), cm. Bigger frame = wider photos at the same arm's length.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder")
    FVector2D FrameSize = FVector2D(12.f, 6.75f);

    // Height of the frame's centre above the lens axis, cm
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder", meta = (Units = "cm"))
    float FrameHeight = 8.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder", meta = (ClampMin = "0.1", Units = "cm"))
    float FrameBarThickness = 0.4f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder")
    FLinearColor FrameColor = FLinearColor(1.f, 0.8f, 0.05f);

    // Film count on the rear face of the body: digits height (cm). Shows "--" when film is unlimited.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Film Counter", meta = (ClampMin = "0.1", Units = "cm"))
    float FilmDigitSize = 1.5f;

    // Where the digits sit, cm from the lens (X < 0 is behind it; the rear face is about X = -5). Y and Z centre them.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Film Counter")
    FVector FilmCounterOffset = FVector(-5.15f, 0.f, 0.f);

    // Dark backing plate behind the digits, width x height (cm)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Film Counter", meta = (ClampMin = "0.1", Units = "cm"))
    FVector2D FilmPlateSize = FVector2D(2.6f, 2.2f);

    // Your eye counts as "looking through the frame" within this angle of the lens axis.
    // Farther off-axis, the shot is a hip shot straight down the lens.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder", meta = (ClampMin = "1.0", ClampMax = "89.0", Units = "deg"))
    float FrameMaxEyeAngle = 35.f;

    // Limits on the frame-finder photo's width (the frame covers more when held close to the eye)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder", meta = (ClampMin = "1.0", Units = "deg"))
    float MinShotFov = 12.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera|Frame Finder", meta = (ClampMin = "1.0", Units = "deg"))
    float MaxShotFov = 75.f;

    // A hand this close (cm, from the camera's centre) can grab it
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo Camera", meta = (ClampMin = "1.0", Units = "cm"))
    float GrabRadius = 25.f;

    // Extra rotation in the hand. Zero = the lens points exactly along the controller ray.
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

    // Middle of the side grip that hand wraps, in the camera's own space (lens at the origin, looking +X)
    static FVector GripPoint(EControllerHand HandId)
    {
        return FVector(-2.6f, HandId == EControllerHand::Left ? -3.9f : 3.9f, -0.3f);
    }

    // Clip onto the strap now
    UFUNCTION(BlueprintCallable, Category = "Photo Camera")
    void Holster();

    // Is this hand close enough, and allowed? (a hand can't grab a camera strapped to that same hand)
    bool CanBeGrabbedBy(const USceneComponent* Hand) const;

    // Hand = the grip controller (used for grab/release checks). AimPose = where the camera attaches;
    // null attaches to Hand itself.
    void Grab(USceneComponent* Hand, EControllerHand HandId, USceneComponent* AimPose = nullptr);

    // Let go: back onto the strap if near it, otherwise floats where it is
    void Release();

    bool IsHeldBy(const USceneComponent* Hand) const;

    UFUNCTION(BlueprintPure, Category = "Photo Camera")
    EPhotoCameraState GetState() const { return State; }

    UFUNCTION(BlueprintCallable, Category = "Photo Camera")
    FPhotoResult TakePhoto();

    UFUNCTION(BlueprintPure, Category = "Photo Camera")
    UTextureRenderTarget2D* GetViewfinderTexture() const;

    // Where the next shot would come from: the eye through the frame finder, or the lens (hip shot)
    UFUNCTION(BlueprintPure, Category = "Photo Camera")
    bool GetShotView(FVector& OutLocation, FVector& OutDirection, float& OutFovDeg) const;

    // For the console test (Photo.Hold): hold the camera in front of the given view component
    void HoldInFront(USceneComponent* View, const FVector& Offset);

protected:
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    void SetState(EPhotoCameraState NewState);
    void LayoutFrameFinder();

    // Film count on the rear face: the digits, their backing plate, and the number they show
    void LayoutFilmCounter();
    void RefreshFilmCounter();

    // The view of the shot in progress, so HandleShutter captures exactly what was scored
    bool bHasPendingShot = false;
    FVector PendingShotLocation = FVector::ZeroVector;
    FVector PendingShotDirection = FVector::ForwardVector;
    float PendingShotFov = 40.f;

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

    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> FilmText;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> FilmPlate;

    // The film number currently on the text (-2 = not shown yet), so the text is only rebuilt when it changes
    int32 ShownFilm = -2;

    // /Game/UI/Camera/M_CameraScreen, used when the settings asset has no Viewfinder Material
    UPROPERTY()
    TObjectPtr<UMaterialInterface> DefaultScreenMaterial;

    FTimerHandle LiveTimer;
    FTimerHandle ReviewTimer;
};

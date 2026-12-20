#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "StrokeDetector.h"
#include "VRSwimPawn.generated.h"

class USceneComponent;
class UCameraComponent;
class UMotionControllerComponent;
class UStaticMeshComponent;
class UStaticMesh;
class UInputMappingContext;
class UInputAction;
class UHandMotionTracker;
class USwimMovementComponent;
class UVRComfortComponent;
class UWaterSoundscape;
class APhotoCamera;
class UPhotoCameraSettings;
class UDiveWatch;
class UExhaleBubbles;
class UHandTouchPad;
class UDiveGearComponent;
class ADiveMenu;
class UMotionControllerComponent;
struct FInputActionValue;

UCLASS()
class WATERBASIC_API AVRSwimPawn : public APawn
{
    GENERATED_BODY()

public:
    AVRSwimPawn();
    
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Swim")
    TObjectPtr<USwimMovementComponent> Swim;
    
    // Music, waves, underwater ambience, footsteps and splashes
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sound")
    TObjectPtr<UWaterSoundscape> Soundscape;

    // ---- EX 13: comfort (vignette + snap turn) ----
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UVRComfortComponent> Comfort;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> SnapTurnAction;

    // Console: ToggleVignette
    UFUNCTION(Exec)
    void ToggleVignette();

    // ---- Photo hunt: a camera you grab (grip near it), shoot (trigger of that hand) and let go ----

    // Chest strap. The camera starts here and clips back on when released near it.
    // Placed every frame from the headset using HolsterChestOffset (there is no tracked chest).
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Photo")
    TObjectPtr<USceneComponent> CameraHolster;

    // Where the chest strap sits relative to the eyes at reference height: X = forward (along where you're facing),
    // Y = right, Z = up. Follows the head's turn left/right, but not looking up/down or tilting.
    // Scaled by GetHolsterScale() so short players, children and seated players get holsters in reach.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo")
    FVector HolsterChestOffset = FVector(12.f, 0.f, -30.f);

    // Eye height above the floor at which the holsters are full size
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo")
    float ReferenceEyeHeightCm = 160.f;

    // The smallest the holsters, slots and clips get (short players, children, lying down)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo", meta = (ClampMin = "0.1", ClampMax = "1.0"))
    float MinHolsterScale = 0.55f;

    // Current holster scale, 1 = full size. Gear slots, slot marks and clips use it too.
    float GetHolsterScale() const { return HolsterScale; }

    // Which camera to spawn. A Blueprint child of APhotoCamera can swap in a real mesh.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Photo")
    TSubclassOf<APhotoCamera> PhotoCameraClass;

    // FOV, range, film count, shutter sound and viewfinder for the spawned camera (EX 16).
    // Empty = the PhotoCameraSettings defaults (24 shots, no sound, blank viewfinder screen).
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Photo")
    TObjectPtr<UPhotoCameraSettings> PhotoCameraSettings;

    // The dive watch on the left wrist: health and air rings, and a screen with three modes (money, surface,
    // fish finder). Touch the crown with a fingertip of the right hand to change mode; touch the face in fish finder
    // mode to pick another fish. The left trigger (empty hand) changes mode too. Replaces the floating wrist text,
    // the right-wrist watch and the compass.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dive")
    TObjectPtr<UDiveWatch> Watch;

    // Exhale bubbles for divers with an air tank (fewer with a rebreather)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dive")
    TObjectPtr<UExhaleBubbles> ExhaleBubbles;

    // The camera spawned at BeginPlay
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Photo")
    TObjectPtr<APhotoCamera> PhotoCamera;

    // Tracking space origin. Head and hands are all positioned relative to THIS, not the pawn root.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<USceneComponent> VROrigin;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UCameraComponent> Camera;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UMotionControllerComponent> LeftController;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UMotionControllerComponent> RightController;

    // Fins and scooter slots, carry slots, flashlight and supplies (see DiveGear.h)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dive")
    TObjectPtr<UDiveGearComponent> Gear;

    // The controllers' AIM poses (where the controller "points", like a laser). The photo camera is held here
    // so its lens follows the controller ray instead of the tilted grip pose.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UMotionControllerComponent> LeftAim;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UMotionControllerComponent> RightAim;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UStaticMeshComponent> LeftHandMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UStaticMeshComponent> RightHandMesh;

    // ---- EX 10: hand velocity trackers ----
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UHandMotionTracker> LeftTracker;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UHandMotionTracker> RightTracker;

    // ---- EX 11: stroke detection ----
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
    TObjectPtr<UStrokeDetector> StrokeDetector;

    // ---- Enhanced Input assets (create in the Content Browser, assign in the Details panel) ----
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputMappingContext> DefaultMappingContext;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> LeftGripAction;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> RightGripAction;

    // Right stick up / down: tip the body to dive or climb
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> SwimTiltAction;

    // Left stick forward / back (the move action only carries left / right)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> WalkForwardAction;

    // Click the left stick to sprint on land; it lasts until you let the stick go
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> SprintAction;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> LeftTriggerAction;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> RightTriggerAction;

    // ---- Menu: left controller menu button opens Resume / Return to Hub / Exit Game ----

    // Defaults to /Game/Game/InputActions/IA_Menu (mapped to OculusTouch_Left_Menu_Click in IMC_VRSwim)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> MenuAction;

    // Left thumbstick (Axis2D) walking on land. Defaults to /Game/Game/InputActions/IA_Move
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
    TObjectPtr<UInputAction> MoveAction;

    // Stick values below this are ignored (Quest sticks drift a little)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input")
    float MoveDeadZone = 0.2f;

    // Desktop testing without a headset. Console: Walk.Stick <X> <Y>  (Walk.Stick 0 0 stops)
    UFUNCTION(Exec)
    void WalkStick(float X, float Y) { MoveStick = FVector2D(X, Y); bDebugStick = !MoveStick.IsNearlyZero(); }

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu")
    TSubclassOf<ADiveMenu> MenuClass;

    // Where the menu opens, from the eyes: X = forward (along where you're facing), Y = right, Z = up
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Menu")
    FVector MenuOffset = FVector(95.f, 0.f, -5.f);

    // Opens the menu, or closes it if it's open. Console: ToggleMenu
    UFUNCTION(Exec, BlueprintCallable, Category = "Menu")
    void ToggleMenu();

    // ---- Debug ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
    float HandSphereRadius = 5.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
    bool bDrawVelocityArrows = true;

    // Arrow length in seconds of travel (cm per cm/s)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
    float VelocityArrowScale = 0.3f;

    // Slides the origin along X to prove the hand velocity doesn't react to it
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
    bool bDebugMoveOrigin = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
    float DebugOriginSpeed = 100.f;

    // Console command: type ToggleDebugOriginMove while playing
    UFUNCTION(Exec)
    void ToggleDebugOriginMove() { bDebugMoveOrigin = !bDebugMoveOrigin; }

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
    float ThrustArrowScale = 0.2f;

    UFUNCTION()
    void HandleStroke(EHandSide Hand, FVector Impulse);

    // Console: DebugStroke fakes a forward stroke, DebugDive a strong downward one (no headset needed).
    // Both go through the swim component, so they only work in the water or floating at the surface.
    UFUNCTION(Exec)
    void DebugStroke();

    UFUNCTION(Exec)
    void DebugDive();

    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void PawnClientRestart() override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    // One handler per action, with the hand passed in by the binding
    void OnGrip(EHandSide Side);
    void OnGripReleased(EHandSide Side);
    void OnTrigger(EHandSide Side);
    void OnTriggerReleased(EHandSide Side);
    void OnSnapTurn(const FInputActionValue& Value);
    void OnSnapTurnReleased();
    void OnMenu() { ToggleMenu(); }

    TWeakObjectPtr<ADiveMenu> ActiveMenu;

    // Gloved hand meshes: [0] left, [1] right
    UPROPERTY(Transient)
    TObjectPtr<UStaticMesh> HandOpen[2];
    UPROPERTY(Transient)
    TObjectPtr<UStaticMesh> HandGrip[2];
    void SetHandPose(EHandSide Side, bool bGrip);
    // Seats a gloved hand on its controller: the closed fist wraps the grip pose (see HandGripPose).
    void SeatHand(EHandSide Side);
    // Where a hand mesh goes relative to whatever it is holding by the fist. Forward = wrist to knuckles,
    // Back = out of the back of the hand, both in the held thing's space; Fist = the middle of the fist there.
    void OnSwimTilt(const FInputActionValue& Value);
    void OnWalkForward(const FInputActionValue& Value);
    void OnWalkForwardReleased() { ForwardStick = 0.f; }
    void OnSprint();
    float ForwardStick = 0.f;
    void OnSwimTiltReleased() { TiltStick = 0.f; }
    float TurnStick = 0.f;
    float TiltStick = 0.f;
public:
    // Desktop testing (console: Swim.Stick <turn> <tilt>)
    void SetTestStick(float Turn, float Tilt) { TurnStick = Turn; TiltStick = Tilt; }
private:
    static FTransform HandGripPose(const FVector& Forward, const FVector& Back, const FVector& Fist);

    // Laser pointer for menus and boards: a thin beam from each hand's aim pose while it points at a button (or a menu is open).
    // The trigger presses the button under the beam.
    void UpdateMenuPointers();
    bool TryPointerSelect(EHandSide Side);
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Beam[2];
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> BeamDot[2];
    TWeakObjectPtr<UHandTouchPad> Hovered[2];

    bool bSnapLatched = false;
    FVector2D MoveStick = FVector2D::ZeroVector;
    bool bDebugStick = false;
    void OnMove(const FInputActionValue& Value);
    void OnMoveReleased() { if (!bDebugStick) MoveStick = FVector2D::ZeroVector; }
    void ApplyWalkInput();

    UMotionControllerComponent* GetHand(EHandSide Side) const;
    UMotionControllerComponent* GetAim(EHandSide Side) const;

    // Moves the chest strap under the headset
    void UpdateCameraHolster();
    // Smooths HolsterScale toward the head's recent height above the floor
    void UpdateHolsterScale(float DeltaSeconds);
    // Feeds the right index fingertip to the watch so touching the crown or face works
    void UpdateWatchTouch();
    float HolsterScale = 1.f;
    float RecentHeadMax = 0.f;     // highest head height lately (cm above the floor); falls slowly once it stops rising
    float RecentHeadHold = 0.f;    // seconds left before RecentHeadMax starts to fall, so a crouch or look down doesn't shrink the holsters
    bool bHolsterScaleReady = false;
    static EControllerHand ToControllerHand(EHandSide Side);

    void Announce(const TCHAR* Message, const FColor& Color) const;

    // Stretch: haptic tick
    void HapticTick(EControllerHand Hand);
    void StopHaptic(EControllerHand Hand);
    FTimerHandle LeftHapticTimer;
    FTimerHandle RightHapticTimer;
};

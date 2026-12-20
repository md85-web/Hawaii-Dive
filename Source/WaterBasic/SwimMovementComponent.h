#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PawnMovementComponent.h"
#include "SwimMovementComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSwimBoundaryEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSwimStepEvent, bool, bInWaterStep);

UCLASS(ClassGroup = (Movement), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API USwimMovementComponent : public UPawnMovementComponent
{
    GENERATED_BODY()

public:
    USwimMovementComponent();

    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTickFunction) override;

    // ---- VR support (EX 12) ----
    /** Optional: a component (the camera) that says WHERE the body is sideways. Null = use the updated component. */
    void SetWaterProbe(USceneComponent* InProbe) { WaterProbe = InProbe; }

    /** The point used for all water tests: head XY, fixed height above the tracking origin. */
    FVector GetProbeLocation() const;

    /** Height above the tracking origin (floor) of the body point used for water tests. Fixed, so real crouching can't fight the float. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|VR")
    float ProbeHeightCm = 110.f;

    /** Sweep the probe sphere through the world so you can't swim through walls (VR pawn only). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|VR")
    bool bSweepProbe = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|VR")
    float ProbeRadius = 30.f;

    /** Keep the headset out of the ground, rocks, coral and trunks: a small sphere is swept from the body to the head,
     *  and if it hits something the whole pawn is pushed back so the head stops at the surface. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|Head Collision")
    bool bHeadCollision = true;

    /** Radius of the head sphere (cm). A bit bigger than the near clip plane so you can't see through a surface. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|Head Collision", meta=(ClampMin="2"))
    float HeadRadius = 15.f;

    /** If the head can't be pushed out (e.g. kneeling into the ground while walking), the view fades to black
     *  over this much remaining depth (cm). 0 = never fade. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|Head Collision", meta=(ClampMin="0"))
    float HeadFadeDepth = 15.f;

    /** How fast the fade follows (per second). */
    UPROPERTY(EditAnywhere, Category="Swim|Head Collision", meta=(ClampMin="0.1"))
    float HeadFadeSpeed = 12.f;

    /** At the surface, this much accumulated downward stroke (cm/s) triggers a dive. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|VR")
    float StrokeDiveThreshold = 60.f;

    /** The accumulated dive stroke drains at this rate (cm/s per second), so tiny wiggles never add up. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|VR")
    float DiveChargeDecay = 120.f;

    /** If true, floating at the surface uses water drag instead of air drag (so surface paddling doesn't coast forever). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swim|VR")
    bool bSurfaceUsesWaterDrag = false;
    
    // ---- Water boundary events ----
    UPROPERTY(BlueprintAssignable, Category = "Swim|Events")
    FSwimBoundaryEvent OnEnteredWater;

    UPROPERTY(BlueprintAssignable, Category = "Swim|Events")
    FSwimBoundaryEvent OnExitedWater;

    // ---- Water tuning ----
    // Thrust acceleration (cm/s^2). Terminal speed = SwimAcceleration / drag.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0"))
    float SwimAcceleration = 800.f;

    // Drag (1/s) with no zone. Higher = stops faster.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0.01"))
    float BaseWaterDrag = 0.7f;

    // Zone drag coefficient is multiplied by this and added to BaseWaterDrag
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0"))
    float ZoneDragInfluence = 1.f;

    // Upgrade shop: scales thrust and top speed together (set each frame from the progression subsystem)
    UPROPERTY(BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0.1"))
    float SpeedMultiplier = 1.f;

    // Upgrade shop (set each frame from UProgressionSubsystem)
    UPROPERTY(BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0.05"))
    float DragMultiplier = 1.f;       // dive suit

    UPROPERTY(BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0.1"))
    float StrokeMultiplier = 1.f;     // fins

    // ---- Scooter (bought in the shop): hold A or Shift to boost along your view direction ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Scooter", meta = (ClampMin = "1.0"))
    float ScooterBoost = 1.9f;        // speed multiplier while running

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Scooter", meta = (ClampMin = "1.0", Units = "s"))
    float ScooterSeconds = 20.f;      // full battery

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Scooter", meta = (ClampMin = "0.0"))
    float ScooterRechargeRate = 1.5f; // battery seconds regained per second when not running

    UFUNCTION(BlueprintPure, Category = "Swim|Scooter")
    bool IsScooterActive() const { return bScooterActive; }

    UFUNCTION(BlueprintPure, Category = "Swim|Scooter")
    float GetScooterFraction() const { const float Max = EffScooterSeconds > 0.f ? EffScooterSeconds : ScooterSeconds; return Max > 0.f ? FMath::Clamp(ScooterCharge / Max, 0.f, 1.f) : 0.f; }

    // Terminal velocity clamp (cm/s)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "1"))
    float MaxSwimSpeed = 600.f;

    // How far (cm) above the surface before you count as out of the water. 0 = leave at the line.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0"))
    float ExitHysteresis = 0.f;

    // Below this speed (cm/s) in water, velocity snaps to zero
    UPROPERTY(EditAnywhere, Category = "Swim", meta = (ClampMin = "0"))
    float StopSpeed = 0.01f;

    // ---- Out of water ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Air")
    float Gravity = 980.f;

    // Horizontal-only steering while out of the water (cm/s^2)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Air")
    float AirAcceleration = 400.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Air", meta = (ClampMin = "0.01"))
    float AirDrag = 1.f;

    // ---- Surface behavior ----
    // Out of the water, the surface holds you up. Dive, jump in, or fall fast to go back in.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface")
    bool bSurfaceHoldsYouUp = true;

    // Height (cm) above the surface where you rest after leaving the water
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float SurfaceRestOffset = 30.f;

    // Downward speed (cm/s) above which you break through the surface
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float PlungeSpeed = 150.f;

    // After entering the water, exit is blocked for this long (stops flicker at the line)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float EntryGraceTime = 0.25f;

    // Downward speed (cm/s) added when you deliberately dive in
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float DiveImpulse = 250.f;

    // Vertical input (0 to 1, downward) needed to count as a dive. C gives 1.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0", ClampMax = "1"))
    float DiveInputThreshold = 0.5f;

    // Upward launch speed (cm/s) when jumping from the ground or the surface
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float JumpVelocity = 600.f;

    // Extra drag (1/s) applied right after leaving the water, to bleed off swim momentum smoothly
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float ExitDamping = 4.f;

    // How long (s) the extra exit drag lasts. 0 disables it.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float ExitDampTime = 0.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface")
    bool bBobAtSurface = true;

    // Bob height (cm) either side of the rest height
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float BobAmplitude = 4.f;

    // Bobs per second (Hz)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0"))
    float BobFrequency = 0.5f;

    // How quickly you ease up to the rest height after leaving the water
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0.1"))
    float SurfaceSettleSpeed = 3.f;

    // How quickly the bob fades in once floating
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Surface", meta = (ClampMin = "0.1"))
    float BobFadeInSpeed = 2.f;

    UFUNCTION(BlueprintPure, Category = "Swim")
    bool IsInWater() const { return bInWater; }

    // ---- Turning the body in the water: twist to face a new way, tip head-down to dive, keep turning and drifting ----
    // Stick input, -1..1. Yaw: right is positive. Pitch: positive tips the head forward and down.
    void SetTurnInput(float Yaw, float Pitch) { TurnYawInput = Yaw; TurnPitchInput = Pitch; }
    // A stroke off to one side twists you: Lever = hand relative to the body, DeltaVelocity = the push it gave
    void AddTwistImpulse(const FVector& Lever, const FVector& DeltaVelocity);
    // How far the body is from upright, degrees
    float GetBodyTilt() const;
    float GetTurnRate() const { return FMath::Abs(YawRate) + FMath::Abs(PitchRate) + FMath::Abs(RollRate); }

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0"))
    float YawSpeed = 90.f;            // stick fully over, deg/s

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0"))
    float PitchSpeed = 70.f;          // deg/s

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0.1"))
    float TurnResponse = 4.f;         // how quickly the turn follows the stick, and how long it carries on after (1/s)

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0", ClampMax = "90"))
    float MaxPitch = 90.f;            // 90 = straight down or straight up

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0"))
    float TwistGain = 0.015f;         // deg/s of twist per (cm of lever x cm/s of push)

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "10"))
    float UprightSpeed = 120.f;       // how fast you stand back up out of the water, deg/s
    /** How fast turning, tipping and rolling die away after you let go (1/s). Lower = longer drift. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0.05"))
    float AngularDrag = 3.5f;
    /** Roll speed (deg/s) at full stick or stroke gain, and the most you can roll over (deg). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0"))
    float RollSpeed = 70.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0", ClampMax = "180"))
    float MaxRoll = 75.f;
    /** When "keep horizon level" is on: how fast roll rights itself (deg/s). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Turn", meta = (ClampMin = "0"))
    float LevelSpeed = 35.f;

    // Drag while swimming is scaled by this: below 1 you glide further after each stroke
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim", meta = (ClampMin = "0.05"))
    float GlideDragScale = 1.f;

    // ---- Walking on land (standing mode outside the water) ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk")
    bool bEnableWalking = true;

    // Thumbstick walking speed (cm/s). Kept slow for VR comfort.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0"))
    float WalkSpeed = 260.f;

    // Walking speed is multiplied by this while sprinting
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Walk", meta = (ClampMin = "1"))
    float SprintMultiplier = 1.9f;

    UPROPERTY(Transient, BlueprintReadWrite, Category = "Swim|Walk")
    bool bSprinting = false;

    // How quickly walking speed follows the stick (1/s)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0.1"))
    float WalkResponse = 8.f;

    // Highest step (cm) you can walk up in one go; drops deeper than twice this make you fall
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0"))
    float MaxStepUp = 45.f;

    // Steeper ground than this (degrees) can't be stood on
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0", ClampMax = "89"))
    float MaxWalkSlopeDeg = 50.f;

    // You can stand while the water over the ground is at most this deep (cm); deeper and you float
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0"))
    float WadeDepthCm = 110.f;

    // How quickly the floor height follows steps and slopes (1/s)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0.1"))
    float StepSmoothing = 15.f;

    // Wading: while swimming in shallow water, pushing the thumbstick lowers you to the seabed and walks you out.
    // This is how far below you (cm) the seabed may be for that to engage.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0"))
    float WadeReachCm = 220.f;

    // Pushing the thumbstick while treading water at the surface moves you along it at this speed (cm/s)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "0"))
    float SurfaceMoveSpeed = 140.f;

    // Distance between footstep events while walking or wading (cm)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walk", meta = (ClampMin = "10"))
    float StepLengthCm = 75.f;

    // Fired each stride while walking. bInWaterStep is true while wading through water.
    UPROPERTY(BlueprintAssignable, Category = "Walk")
    FSwimStepEvent OnFootstep;

    UFUNCTION(BlueprintPure, Category = "Walk")
    bool IsFloating() const { return bIsFloating; }

    UFUNCTION(BlueprintPure, Category = "Walk")
    bool IsWalking() const { return bWalking; }

    // True while in shallow water with walkable seabed below: the thumbstick can wade you toward the shore
    UFUNCTION(BlueprintPure, Category = "Walk")
    bool CanWade() const { return bWadeAvailable; }

    // Jump from the ground or from floating on the surface (no effect in water)
    void Jump();

    // Instant velocity change from a stroke (VR hands or mouse). In the water it moves you;
    // floating at the surface only the sideways part counts and a strong downward stroke dives;
    // airborne or outside every zone it is ignored.
    // bFromHands: scaled by the Fins upgrade. Other pushes (e.g. out-of-breath lift) pass false.
    void AddStrokeImpulse(const FVector& DeltaVelocity, bool bFromHands = true);

    // Thrust forward from rest for Duration seconds, then measure the coast distance
    void StartTestPulse(float Duration = 1.f);

private:
    
    TWeakObjectPtr<USceneComponent> WaterProbe;
   float SurfaceDiveCharge = 0.f;
   FVector ResolveProbeMove(const FVector& ProbeStart, const FVector& Delta, FHitResult& OutHit);
    void ResolveHead(float DeltaTime);
    void UpdateBodyRotation(float DeltaTime);
    void RotateAboutHead(const FQuat& Turn);
    /** Forward, right and up of the diver in the world, from where the head is facing (yaw only, so looking up or down does not tip them). */
    void GetHeadAxes(FVector& OutForward, FVector& OutRight, FVector& OutUp) const;
    bool IsHeadUnderSurface() const;
    float TurnYawInput = 0.f, TurnPitchInput = 0.f;
    float YawRate = 0.f, PitchRate = 0.f, RollRate = 0.f;   // deg/s; they coast when drift is on
    float HeadFade = 0.f;
    bool bHeadFadeActive = false;
    void UpdateWaterState(const FVector& Location, const FVector& Input);
    void SetInWater(bool bNew, bool bDeliberateDive = false);
    FVector IntegrateSegment(const FVector& Input, float Dt);
    void StepExact(const FVector& VTarget, float K, float Dt, FVector& OutDelta);

    bool bInWater = false;
    float CurrentDrag = 1.f;

    // Walking
    bool bWalking = false;
    float StepAccum = 0.f;
    bool bWadeAvailable = false;
    bool FindGround(const FVector& At, float TopZ, float BottomZ, float& OutGroundZ) const;
    bool CanStandOn(float GroundZ) const;
    void TickWalking(const FVector& Start, const FVector& Input, float DeltaTime);

    // Edge wall: the diver can never leave the water zone's footprint (past it there is no water, so you would fall forever)
    TWeakObjectPtr<class AZoneActor> EdgeZone;
    void KeepInsideZone(const FVector& Probe);

#if !UE_BUILD_SHIPPING
public:
    // Dev tools (testing builds only): free-fly through everything, to inspect the map quickly
    bool IsDevFly() const { return bDevFly; }
    void SetDevFly(bool bOn) { bDevFly = bOn; Velocity = FVector::ZeroVector; }
    float GetDevFlySpeed() const { return DevFlySpeeds[DevFlySpeedIdx]; }
    void CycleDevFlySpeed() { DevFlySpeedIdx = (DevFlySpeedIdx + 1) % 4; }
private:
    bool bDevFly = false;
    int32 DevFlySpeedIdx = 1;
    static constexpr float DevFlySpeeds[4] = { 600.f, 2500.f, 8000.f, 25000.f };   // cm/s
#endif

public:
    // How far inside the zone's edge the invisible wall sits
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swim|Edge", meta = (ClampMin = "0.0", Units = "cm"))
    float EdgeWallMargin = 400.f;

private:
    // Surface state
    bool bHasZone = false;
    float CachedSurfaceZ = 0.f;
    float GraceRemaining = 0.f;
    bool bHasSubmerged = false;
    bool bGrounded = false;
    bool bIsFloating = false;
    bool bScooterActive = false;
    float ScooterCharge = -1.f;       // set to full on first use
    float EffScooterSeconds = 0.f;    // battery size with the shop tier applied
    void UpdateScooter(float DeltaTime, FVector& Input);
    float BobPhase = 0.f;
    float BobWeight = 0.f;
    float LastBobOffset = 0.f;
    float ExitDampRemaining = 0.f;

    // Test pulse / glide measurement
    bool bPulseActive = false;
    float PulseRemaining = 0.f;
    FVector PulseDir = FVector::ForwardVector;
    bool bMeasuringGlide = false;
    FVector GlideStart = FVector::ZeroVector;
    float GlideSpeedAtRelease = 0.f;
    float PredictedGlide = 0.f;
    int32 TestFrames = 0;
    float TestTime = 0.f;
};

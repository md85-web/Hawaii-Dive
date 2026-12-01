#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PawnMovementComponent.h"
#include "SwimMovementComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSwimBoundaryEvent);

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

    // Jump from the ground or from floating on the surface (no effect in water)
    void Jump();

    // Instant velocity change from a stroke (VR hands or mouse). In the water it moves you;
    // floating at the surface only the sideways part counts and a strong downward stroke dives;
    // airborne or outside every zone it is ignored.
    void AddStrokeImpulse(const FVector& DeltaVelocity);

    // Thrust forward from rest for Duration seconds, then measure the coast distance
    void StartTestPulse(float Duration = 1.f);

private:
    
    TWeakObjectPtr<USceneComponent> WaterProbe;
   float SurfaceDiveCharge = 0.f;
   FVector ResolveProbeMove(const FVector& ProbeStart, const FVector& Delta, FHitResult& OutHit);
    void UpdateWaterState(const FVector& Location, const FVector& Input);
    void SetInWater(bool bNew, bool bDeliberateDive = false);
    FVector IntegrateSegment(const FVector& Input, float Dt);
    void StepExact(const FVector& VTarget, float K, float Dt, FVector& OutDelta);

    bool bInWater = false;
    float CurrentDrag = 1.f;

    // Surface state
    bool bHasZone = false;
    float CachedSurfaceZ = 0.f;
    float GraceRemaining = 0.f;
    bool bHasSubmerged = false;
    bool bGrounded = false;
    bool bIsFloating = false;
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

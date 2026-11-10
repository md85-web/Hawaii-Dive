#include "SwimMovementComponent.h"
#include "SwimDebug.h"
#include "ZoneSubsystem.h"
#include "GameFramework/Pawn.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "CollisionQueryParams.h"

DEFINE_LOG_CATEGORY_STATIC(LogSwim, Log, All);

USwimMovementComponent::USwimMovementComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
}

FVector USwimMovementComponent::GetProbeLocation() const
{
    if (!UpdatedComponent) return FVector::ZeroVector;

    const FVector OriginLoc = UpdatedComponent->GetComponentLocation();
    if (const USceneComponent* Probe = WaterProbe.Get())
    {
        // Follow the head sideways, but hold a fixed height above the tracking origin
        FVector P = Probe->GetComponentLocation();
        P.Z = OriginLoc.Z + ProbeHeightCm;
        return P;
    }
    return OriginLoc;
}

void USwimMovementComponent::SetInWater(bool bNew, bool bDeliberateDive)
{
    if (bNew == bInWater) return;
    bInWater = bNew;
    SurfaceDiveCharge = 0.f;
    if (bInWater)
    {
        GraceRemaining = EntryGraceTime;
        ExitDampRemaining = 0.f;
        bHasSubmerged = false; // must get fully under before the easy-exit rule applies
        if (bDeliberateDive)
        {
            Velocity.Z -= DiveImpulse;
            Velocity = Velocity.GetClampedToMaxSize(MaxSwimSpeed);
        }
        OnEnteredWater.Broadcast();
    }
    else
    {
        ExitDampRemaining = ExitDampTime; // swim momentum fades out smoothly in TickComponent
        OnExitedWater.Broadcast();
    }
}

void USwimMovementComponent::UpdateWaterState(const FVector& Location, const FVector& Input)
{
    FWaterSample Water;
    if (const UWorld* World = GetWorld())
    {
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            Zones->QueryWater(Location, Water);
        }
    }

    bHasZone = (Water.Zone != nullptr);
    if (!bHasZone)
    {
        CurrentDrag = BaseWaterDrag;
        SetInWater(false);
        return;
    }

    CachedSurfaceZ = Water.SurfaceZ;
    CurrentDrag = BaseWaterDrag + ZoneDragInfluence * Water.DragCoefficient;
    const float Depth = Water.DepthCm; // positive = below the surface
    const bool bWantsDive = Input.Z < -DiveInputThreshold;

    if (bInWater)
    {
        if (Depth > 0.f) bHasSubmerged = true;

        // Easy exit, but only after being fully under at least once since entering
        if (bHasSubmerged && GraceRemaining <= 0.f && !bWantsDive && Depth <= -ExitHysteresis)
        {
            SetInWater(false);
        }
    }
    else
    {
        // Deliberate re-entry: dive input while resting at or near the surface
        const bool bAtSurface = Depth > -(SurfaceRestOffset + BobAmplitude + 5.f);
        if (bWantsDive && bAtSurface)
        {
            SetInWater(true, /*bDeliberateDive=*/true);
        }
        else if (Depth > 1.f)
        {
            // Already below the surface (spawned or teleported in): just be in the water
            SetInWater(true);
        }
    }
}

// Exact solution of dv/dt = K * (VTarget - v) over Dt  (same as dv/dt = a - K*v with VTarget = a/K)
void USwimMovementComponent::StepExact(const FVector& VTarget, float K, float Dt, FVector& OutDelta)
{
    const float Decay = FMath::Exp(-K * Dt);   // frame-rate-independent decay factor
    const FVector V0 = Velocity;
    Velocity = VTarget + (V0 - VTarget) * Decay;
    OutDelta = VTarget * Dt + (V0 - VTarget) * ((1.f - Decay) / K);
}

FVector USwimMovementComponent::IntegrateSegment(const FVector& Input, float Dt)
{
    if (Dt <= 0.f) return FVector::ZeroVector;

    FVector Delta = FVector::ZeroVector;

    if (bInWater)
    {
        const float K = FMath::Max(CurrentDrag, 0.01f);
        // Terminal velocity for this input, clamped to the max swim speed
        const FVector VTarget = (Input * (SwimAcceleration / K)).GetClampedToMaxSize(MaxSwimSpeed);
        StepExact(VTarget, K, Dt, Delta);
    }
    else
    {
        // At the surface a VR swimmer can paddle, so optionally use water drag there
        const float K = FMath::Max((bIsFloating && bSurfaceUsesWaterDrag) ? CurrentDrag : AirDrag, 0.01f);
        const FVector Accel = FVector(Input.X, Input.Y, 0.f) * AirAcceleration + FVector(0.f, 0.f, -Gravity);
        StepExact(Accel / K, K, Dt, Delta);
    }
    return Delta;
}

void USwimMovementComponent::Jump()
{
    if (bInWater) return;
    if (!bGrounded && !bIsFloating) return;   // only jump from the ground or the surface
    Velocity.Z = JumpVelocity;
    bGrounded = false;
    bIsFloating = false;
}

// Sweeps the probe sphere along Delta, sliding once along whatever it hits.
// Returns how far we may actually move. OutHit holds the last blocking hit (if any).
FVector USwimMovementComponent::ResolveProbeMove(const FVector& ProbeStart, const FVector& Delta, FHitResult& OutHit)
{
    OutHit = FHitResult();

    const UWorld* World = GetWorld();
    if (!World) return Delta;

    FCollisionQueryParams Params(SCENE_QUERY_STAT(SwimProbe), false, PawnOwner);
    const FCollisionShape Shape = FCollisionShape::MakeSphere(ProbeRadius);

    FVector Applied = FVector::ZeroVector;
    FVector Remaining = Delta;
    FVector Pos = ProbeStart;

    for (int32 Iter = 0; Iter < 2 && !Remaining.IsNearlyZero(); ++Iter)
    {
        FHitResult Hit;
        if (!World->SweepSingleByChannel(Hit, Pos, Pos + Remaining, FQuat::Identity, ECC_Pawn, Shape, Params))
        {
            Applied += Remaining;
            break;
        }

        OutHit = Hit;

        if (Hit.bStartPenetrating)
        {
            // Already inside something: push out along the normal and stop for this frame
            Applied += Hit.Normal * (Hit.PenetrationDepth + 0.1f);
            break;
        }

        // Move up to the contact (a hair back so we don't stick), then slide along the surface
        const FVector Step = Remaining * Hit.Time + Hit.Normal * 0.5f;
        Applied += Step;
        Pos += Step;
        Remaining = FVector::VectorPlaneProject(Remaining * (1.f - Hit.Time), Hit.Normal);
    }
    return Applied;
}

void USwimMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                           FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    if (!PawnOwner || !UpdatedComponent || DeltaTime <= 0.f) return;
    if (ShouldSkipUpdate(DeltaTime)) return;

    // All water logic works from the probe point (the body), not from the pawn's root
    const FVector Start = GetProbeLocation();
    const FVector Input = ConsumeInputVector().GetClampedToMaxSize(1.f);
    GraceRemaining = FMath::Max(GraceRemaining - DeltaTime, 0.f);
    SurfaceDiveCharge = FMath::Max(SurfaceDiveCharge - DiveChargeDecay * DeltaTime, 0.f);
    UpdateWaterState(Start, Input);

    if (bMeasuringGlide && (!bInWater || !Input.IsNearlyZero()))
    {
        bMeasuringGlide = false;
        UE_LOG(LogSwim, Warning, TEXT("Glide measurement aborted (input or left the water)"));
    }
    if (bPulseActive || bMeasuringGlide)
    {
        ++TestFrames;
        TestTime += DeltaTime;
    }

    // ---- Integrate. A test pulse can end mid-frame, so split the step: thrust, then coast ----
    FVector Delta = FVector::ZeroVector;
    if (bPulseActive)
    {
        const float ThrustTime = FMath::Min(DeltaTime, PulseRemaining);
        PulseRemaining -= ThrustTime;
        Delta += IntegrateSegment(PulseDir, ThrustTime);

        if (PulseRemaining <= KINDA_SMALL_NUMBER)
        {
            bPulseActive = false;
            GlideStart = Start + Delta;                 // position at the release instant
            GlideSpeedAtRelease = Velocity.Size();
            PredictedGlide = GlideSpeedAtRelease / FMath::Max(CurrentDrag, 0.01f);
            bMeasuringGlide = true;
            Delta += IntegrateSegment(FVector::ZeroVector, DeltaTime - ThrustTime);
        }
    }
    else
    {
        Delta = IntegrateSegment(Input, DeltaTime);
    }

    // ---- Out of the water: float and bob on the surface, or hold you up as you fall ----
    bool bFloating = false;
    if (!bInWater && bHasZone && bSurfaceHoldsYouUp)
    {
        const float RestZ = CachedSurfaceZ + SurfaceRestOffset;

        // Judge floating by the base height (bob removed), so the bob can't knock us out of it
        const float BaseZ = Start.Z - LastBobOffset;
        bFloating = BaseZ <= RestZ + 1.f && Velocity.Z <= 0.f && Velocity.Z >= -PlungeSpeed;

        if (bFloating)
        {
            const float NewBaseZ = FMath::FInterpTo(BaseZ, RestZ, DeltaTime, SurfaceSettleSpeed);

            float NewBob = 0.f;
            if (bBobAtSurface)
            {
                BobWeight = FMath::FInterpTo(BobWeight, 1.f, DeltaTime, BobFadeInSpeed);
                BobPhase = FMath::Fmod(BobPhase + 2.f * PI * BobFrequency * DeltaTime, 2.f * PI);
                NewBob = BobAmplitude * BobWeight * FMath::Sin(BobPhase);
            }

            Delta.Z = (NewBaseZ + NewBob) - Start.Z;
            Velocity.Z = 0.f;          // the surface supports us, so gravity isn't accumulating
            LastBobOffset = NewBob;
        }
        else
        {
            // Falling from above, or rising out: the surface acts as a floor, a fast fall plunges in
            const float MinZ = FMath::Min(Start.Z, RestZ);
            if (Start.Z + Delta.Z < MinZ)
            {
                if (Velocity.Z < -PlungeSpeed)
                {
                    SetInWater(true);
                }
                else
                {
                    Delta.Z = MinZ - Start.Z;
                    Velocity.Z = FMath::Max(Velocity.Z, 0.f);
                }
            }
        }
    }

    if (!bFloating)
    {
        BobWeight = 0.f;       // restart the fade-in next time we float
        LastBobOffset = 0.f;
    }
    bIsFloating = bFloating;

    // ---- Exit damping: bleed off swim momentum right after leaving the water ----
    if (!bInWater && ExitDampRemaining > 0.f)
    {
        ExitDampRemaining = FMath::Max(ExitDampRemaining - DeltaTime, 0.f);
        const float Fade = FMath::Exp(-ExitDamping * DeltaTime);   // frame-rate-independent
        Velocity.X *= Fade;
        Velocity.Y *= Fade;
        if (Velocity.Z > 0.f) Velocity.Z *= Fade;   // only bleed upward speed, never slow a fall
    }

    // ---- Move with collision ----
    bGrounded = false;
    FHitResult Hit;
    if (WaterProbe.IsValid() && bSweepProbe)
    {
        // VR path: the root is a plain scene component with no shape, so sweep the body sphere ourselves
        const FVector Applied = ResolveProbeMove(Start, Delta, Hit);
        UpdatedComponent->AddWorldOffset(Applied, false);

        if (Hit.bBlockingHit)
        {
            if (Hit.Normal.Z > 0.7f) bGrounded = true;
            if (FVector::DotProduct(Velocity, Hit.Normal) < 0.f)
            {
                Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);
            }
        }
    }
    else
    {
        SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, Hit);
        if (Hit.IsValidBlockingHit())
        {
            if (Hit.Normal.Z > 0.7f) bGrounded = true;   // record before SlideAlongSurface overwrites Hit
            SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
            if (FVector::DotProduct(Velocity, Hit.Normal) < 0.f)
            {
                Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);
            }
        }
    }

    if (bInWater && Velocity.SizeSquared() < StopSpeed * StopSpeed)
    {
        Velocity = FVector::ZeroVector;
    }
    UpdateComponentVelocity();

    // ---- Glide measurement finished? ----
    if (bMeasuringGlide && Velocity.IsZero())
    {
        bMeasuringGlide = false;
        const float Measured = FVector::Dist(GlideStart, GetProbeLocation());
        const float AvgFPS = TestTime > 0.f ? TestFrames / TestTime : 0.f;
        const FString Msg = FString::Printf(
            TEXT("PULSE TEST @ %.0f avg FPS | release %.1f cm/s | glide measured %.2f cm | predicted v/k %.2f cm | drag %.2f"),
            AvgFPS, GlideSpeedAtRelease, Measured, PredictedGlide, CurrentDrag);
        UE_LOG(LogSwim, Log, TEXT("%s"), *Msg);
        if (GEngine) GEngine->AddOnScreenDebugMessage(SwimDebug::MsgKey::Pulse, 20.f, FColor::Green, Msg);
    }

    SwimDebug::Screen(SwimDebug::MsgKey::Swim, bInWater ? FColor::Cyan : FColor::Yellow,
        FString::Printf(TEXT("Swim: %s | speed %.0f cm/s | drag k=%.2f | %.0f FPS"),
                        bInWater ? TEXT("IN WATER") : (bIsFloating ? TEXT("FLOATING") : TEXT("AIR")),
                        Velocity.Size(), CurrentDrag, 1.f / DeltaTime));
}

void USwimMovementComponent::AddStrokeImpulse(const FVector& DeltaVelocity)
{
    if (bInWater)
    {
        Velocity = (Velocity + DeltaVelocity).GetClampedToMaxSize(MaxSwimSpeed);
        return;
    }

    // Airborne, or outside every zone: strokes do nothing
    if (!bIsFloating) return;

    // At the surface: paddle sideways only, because the surface holds you up
    FVector Flat(Velocity.X + DeltaVelocity.X, Velocity.Y + DeltaVelocity.Y, 0.f);
    Flat = Flat.GetClampedToMaxSize(MaxSwimSpeed);
    Velocity.X = Flat.X;
    Velocity.Y = Flat.Y;

    // A strong downward stroke (hands pulled up, pushing you down) dives
    if (DeltaVelocity.Z < 0.f)
    {
        SurfaceDiveCharge += -DeltaVelocity.Z;
        if (SurfaceDiveCharge >= StrokeDiveThreshold)
        {
            SetInWater(true, /*bDeliberateDive=*/true);
        }
    }
}

void USwimMovementComponent::StartTestPulse(float Duration)
{
    if (!PawnOwner || !bInWater)
    {
        UE_LOG(LogSwim, Warning, TEXT("Test pulse needs the pawn to be in the water"));
        if (GEngine) GEngine->AddOnScreenDebugMessage(SwimDebug::MsgKey::Pulse, 5.f, FColor::Red, TEXT("Pulse test: get in the water first"));
        return;
    }

    const FRotator FlatYaw(0.f, PawnOwner->GetControlRotation().Yaw, 0.f);
    PulseDir = FlatYaw.Vector();          // stay at constant depth
    PulseRemaining = FMath::Max(Duration, 0.01f);
    bPulseActive = true;
    bMeasuringGlide = false;
    Velocity = FVector::ZeroVector;       // always start from rest so runs are comparable
    TestFrames = 0;
    TestTime = 0.f;
}

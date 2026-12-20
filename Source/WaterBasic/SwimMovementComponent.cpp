#include "SwimMovementComponent.h"
#include "WaterAtmosphereSubsystem.h"
#include "ProgressionSubsystem.h"
#include "DiveGear.h"
#include "InputCoreTypes.h"
#include "SwimDebug.h"
#include "SwimSettings.h"
#include "ZoneSubsystem.h"
#include "ZoneActor.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Pawn.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "CollisionQueryParams.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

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
        // Follow the head sideways, but hold a fixed height above the tracking origin. Measured in the body's own
        // frame, so when you tip over to dive the body trails behind the head instead of hanging under it.
        const FVector Head = Probe->GetComponentLocation();
        const float HeadHeight = UpdatedComponent->GetComponentTransform().InverseTransformPositionNoScale(Head).Z;
        return Head + UpdatedComponent->GetComponentQuat().RotateVector(FVector(0.f, 0.f, ProbeHeightCm - HeadHeight));
    }
    return OriginLoc;
}

float USwimMovementComponent::GetBodyTilt() const
{
    if (!UpdatedComponent) return 0.f;
    return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(UpdatedComponent->GetUpVector().Z, -1.f, 1.f)));
}

bool USwimMovementComponent::IsHeadUnderSurface() const
{
    const USceneComponent* Head = WaterProbe.Get();
    return bHasZone && Head && Head->GetComponentLocation().Z < CachedSurfaceZ;
}

void USwimMovementComponent::GetHeadAxes(FVector& F, FVector& R, FVector& U) const
{
    // The BODY's axes, never the head's: looking around must not change what the stick or the strokes turn
    const FQuat Q = UpdatedComponent ? UpdatedComponent->GetComponentQuat() : FQuat::Identity;
    F = Q.GetForwardVector(); R = Q.GetRightVector(); U = Q.GetUpVector();
}

void USwimMovementComponent::AddTwistImpulse(const FVector& Lever, const FVector& DeltaVelocity)
{
    if (!bInWater) return;
    const USwimSettings* S = USwimSettings::Get();
    if (!S->UseStrokeTwist()) return;
    // Torque of the push about the body: L x dV, split along the diver's own axes
    const FVector Torque = FVector::CrossProduct(Lever, DeltaVelocity);
    FVector F, R, U;
    GetHeadAxes(F, R, U);
    YawRate = FMath::Clamp(YawRate + FVector::DotProduct(Torque, U) * TwistGain, -YawSpeed * 1.5f, YawSpeed * 1.5f);
    PitchRate = FMath::Clamp(PitchRate + FVector::DotProduct(Torque, R) * TwistGain * 0.5f, -PitchSpeed * 1.5f, PitchSpeed * 1.5f); // + = nose down
}

// Turns the body about the headset, so what you see pivots around your eyes and they don't move
void USwimMovementComponent::RotateAboutHead(const FQuat& Turn)
{
    const USceneComponent* Head = WaterProbe.Get();
    if (!Head || !UpdatedComponent) return;
    const FVector OldBody = GetProbeLocation();
    const FVector Pivot = Head->GetComponentLocation();
    const FVector NewOrigin = Pivot + Turn.RotateVector(UpdatedComponent->GetComponentLocation() - Pivot);
    UpdatedComponent->SetWorldLocationAndRotation(NewOrigin, Turn * UpdatedComponent->GetComponentQuat());

    // The body swung round with it: if that would put it in rock, push the whole diver clear
    const FVector Swing = GetProbeLocation() - OldBody;
    if (bSweepProbe && !Swing.IsNearlyZero(0.01f))
    {
        FHitResult Hit;
        const FVector Allowed = ResolveProbeMove(OldBody, Swing, Hit);
        UpdatedComponent->AddWorldOffset(Allowed - Swing, false);
    }
}

void USwimMovementComponent::UpdateBodyRotation(float DeltaTime)
{
    if (!UpdatedComponent || !WaterProbe.IsValid()) return;
    const USwimSettings* S = USwimSettings::Get();
    const bool bSwimming = bInWater || (bIsFloating && !bWalking);
    const bool bAdv = S->bAdvancedSwimming;
    const bool bDrift = S->UseDrift();
    const float Blend = 1.f - FMath::Exp(-TurnResponse * DeltaTime);
    const float YawIn = S->UseStickYaw() ? TurnYawInput : 0.f;
    const float PitchIn = S->UseStickPitch() ? TurnPitchInput : 0.f;

    // Rates follow the stick; with drift on they coast down slowly once it is released
    auto Follow = [&](float& Rate, float Target, float Input)
    {
        if (!bSwimming) { Rate = FMath::Lerp(Rate, 0.f, Blend); if (FMath::Abs(Rate) < 0.5f) Rate = 0.f; return; }
        if (FMath::Abs(Input) > 0.f) Rate = FMath::Lerp(Rate, Target, Blend);
        else if (bDrift) { Rate *= FMath::Exp(-AngularDrag * DeltaTime); if (FMath::Abs(Rate) < 0.3f) Rate = 0.f; }
        else             { Rate = FMath::Lerp(Rate, 0.f, Blend); if (FMath::Abs(Rate) < 0.5f) Rate = 0.f; }
    };
    Follow(YawRate, YawIn * YawSpeed, YawIn);
    Follow(PitchRate, PitchIn * PitchSpeed, PitchIn);
    RollRate = 0.f;     // no roll: the horizon is always kept level

    FVector F, R, U;
    if (bSwimming && bAdv)
    {
        // Free flight: turn about the diver's OWN axes, so facing straight down the right stick still turns you like a
        // diver on the spot, tipping goes forward/back of where you face, and roll leans you about your facing
        if (YawRate != 0.f)
        {
            GetHeadAxes(F, R, U);
            RotateAboutHead(FQuat(U, FMath::DegreesToRadians(YawRate * DeltaTime)));
        }
        if (PitchRate != 0.f)
        {
            GetHeadAxes(F, R, U);
            const float Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-F.Z, -1.f, 1.f)));   // + = facing down
            const float Next = FMath::Clamp(Pitch + PitchRate * DeltaTime, -MaxPitch, MaxPitch);
            const float Step = Next - Pitch;
            if (FMath::Abs(Step) > 0.001f) RotateAboutHead(FQuat(R, FMath::DegreesToRadians(Step)));
            else PitchRate = 0.f;                                  // hit straight up or down
        }
        GetHeadAxes(F, R, U);
        const float Roll = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(R.Z, -1.f, 1.f)));          // + = right side up
        // Roll is removed outright: whatever tilt yaw and pitch leave in the horizon is taken out the same frame
        if (FMath::Abs(Roll) > 0.01f) RotateAboutHead(FQuat(F, FMath::DegreesToRadians(-Roll)));
        return;
    }

    // Basic mode, or on land / treading water: turn on the spot about the vertical and stand back up
    if (YawRate != 0.f) RotateAboutHead(FQuat(FVector::UpVector, FMath::DegreesToRadians(YawRate * DeltaTime)));
    if ((!bInWater && PitchIn == 0.f) || !bAdv)
    {
        const float Tilt = GetBodyTilt();
        if (Tilt > 0.05f)
        {
            FVector Axis = FVector::CrossProduct(UpdatedComponent->GetUpVector(), FVector::UpVector);
            if (!Axis.Normalize()) Axis = UpdatedComponent->GetRightVector();
            RotateAboutHead(FQuat(Axis, FMath::DegreesToRadians(FMath::Min(Tilt, UprightSpeed * DeltaTime))));
        }
    }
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
            Velocity = Velocity.GetClampedToMaxSize(MaxSwimSpeed * SpeedMultiplier);
        }
        OnEnteredWater.Broadcast();
    }
    else
    {
        ExitDampRemaining = ExitDampTime; // swim momentum fades out smoothly in TickComponent
        OnExitedWater.Broadcast();
    }
}

void USwimMovementComponent::KeepInsideZone(const FVector& Probe)
{
    UWorld* World = GetWorld();
    if (!World || !PawnOwner) return;

    // Remember the zone we are in; if we are outside every zone (just clamped out, or spawned in one), keep the last one
    if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
    {
        if (AZoneActor* Here = Zones->FindZoneAt(Probe, /*bIgnoreHeight=*/true)) EdgeZone = Here;
    }
    const AZoneActor* Zone = EdgeZone.Get();
    if (!Zone || !Zone->Box) return;

    const FVector C = Zone->Box->Bounds.Origin;
    const FVector E = Zone->Box->Bounds.BoxExtent;
    const float M = FMath::Min(EdgeWallMargin, FMath::Min(E.X, E.Y) * 0.4f);
    FVector Clamped = Probe;
    Clamped.X = FMath::Clamp(Probe.X, C.X - E.X + M, C.X + E.X - M);
    Clamped.Y = FMath::Clamp(Probe.Y, C.Y - E.Y + M, C.Y + E.Y - M);
    const FVector Delta = Clamped - Probe;
    if (Delta.IsNearlyZero(0.1f)) return;

    PawnOwner->AddActorWorldOffset(Delta, false, nullptr, ETeleportType::TeleportPhysics);
    // Soak up the part of the velocity that points at the wall
    if (!FMath::IsNearlyZero(Delta.X) && Velocity.X * Delta.X < 0.f) Velocity.X = 0.f;
    if (!FMath::IsNearlyZero(Delta.Y) && Velocity.Y * Delta.Y < 0.f) Velocity.Y = 0.f;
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
        CurrentDrag = BaseWaterDrag * DragMultiplier;
        SetInWater(false);
        return;
    }

    CachedSurfaceZ = Water.SurfaceZ;
    CurrentDrag = (BaseWaterDrag + ZoneDragInfluence * Water.DragCoefficient) * DragMultiplier * GlideDragScale;
    const float Depth = Water.DepthCm; // positive = below the surface
    const bool bWantsDive = Input.Z < -DiveInputThreshold;

    if (bInWater)
    {
        if (Depth > 0.f) bHasSubmerged = true;

        // Plunged in by a hitch (or spawned) but clearly standing in the air above the water: leave the water state so we can
        // walk or float. (The easy-exit rule below needs a full submersion first.)
        if (!bHasSubmerged && GraceRemaining <= 0.f && !bWantsDive && Depth < -(SurfaceRestOffset + BobAmplitude + 25.f))
        {
            SetInWater(false);
        }

        // Easy exit, but only after being fully under at least once since entering
        // (head-down, the body is above the head: stay swimming while the face is still under)
        if (bHasSubmerged && GraceRemaining <= 0.f && !bWantsDive && Depth <= -ExitHysteresis
            && !(GetBodyTilt() > 45.f && IsHeadUnderSurface()))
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
        const FVector VTarget = (Input * (SwimAcceleration * SpeedMultiplier / K)).GetClampedToMaxSize(MaxSwimSpeed * SpeedMultiplier);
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

bool USwimMovementComponent::FindGround(const FVector& At, float TopZ, float BottomZ, float& OutGroundZ) const
{
    const UWorld* World = GetWorld();
    if (!World || TopZ <= BottomZ) return false;

    constexpr float R = 15.f;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(WalkGround), false, PawnOwner);
    FHitResult Hit;
    const FVector From(At.X, At.Y, TopZ + R);
    const FVector To(At.X, At.Y, BottomZ + R);
    if (!World->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(R), Params))
    {
        return false;
    }
    if (Hit.bStartPenetrating) return false;
    if (Hit.ImpactNormal.Z < FMath::Cos(FMath::DegreesToRadians(MaxWalkSlopeDeg))) return false;
    OutGroundZ = Hit.Location.Z - R;   // sphere bottom: smooth over small bumps
    return true;
}

bool USwimMovementComponent::CanStandOn(float GroundZ) const
{
    // Outside every water zone any ground will do; inside one, the water over it must be shallow
    return !bHasZone || GroundZ >= CachedSurfaceZ - WadeDepthCm;
}

void USwimMovementComponent::TickWalking(const FVector& Start, const FVector& Input, float DeltaTime)
{
    // Horizontal: ease toward stick * WalkSpeed (exact, frame-rate independent)
    const float Speed = WalkSpeed * (bSprinting ? SprintMultiplier : 1.f);
    const FVector Target(Input.X * Speed, Input.Y * Speed, 0.f);
    const float Blend = 1.f - FMath::Exp(-WalkResponse * DeltaTime);
    Velocity = FVector(FMath::Lerp(Velocity.X, Target.X, Blend), FMath::Lerp(Velocity.Y, Target.Y, Blend), 0.f);
    if (Velocity.SizeSquared() < 1.f && Input.IsNearlyZero()) Velocity = FVector::ZeroVector;

    FVector Move = Velocity * DeltaTime;
    const FVector OriginLoc = UpdatedComponent->GetComponentLocation();

    // Walls: sweep the body sphere sideways only
    if (!Move.IsNearlyZero() && WaterProbe.IsValid() && bSweepProbe)
    {
        FHitResult Hit;
        Move = ResolveProbeMove(Start, Move, Hit);
        Move.Z = 0.f;
        if (Hit.bBlockingHit && FVector::DotProduct(Velocity, Hit.Normal) < 0.f)
        {
            Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);
            Velocity.Z = 0.f;
        }
    }

    // Floor at the new spot: too high a step blocks the move, too steep or too deep stops walking
    float GroundZ = OriginLoc.Z;
    const FVector NewProbe = Start + Move;
    if (!FindGround(NewProbe, OriginLoc.Z + MaxStepUp + 20.f, OriginLoc.Z - MaxStepUp * 2.f, GroundZ) || !CanStandOn(GroundZ))
    {
        // Edge of a drop or of deep water: keep walking only if we did not move
        if (!FindGround(Start, OriginLoc.Z + MaxStepUp + 20.f, OriginLoc.Z - MaxStepUp * 2.f, GroundZ) || !CanStandOn(GroundZ))
        {
            bWalking = false;
            UpdateComponentVelocity();
            return;
        }
        // Let the player step off: allow the move and drop out of walking next frame
        UpdatedComponent->AddWorldOffset(Move, false);
        bWalking = false;
        UpdateComponentVelocity();
        return;
    }
    if (GroundZ - OriginLoc.Z > MaxStepUp)
    {
        Move = FVector::ZeroVector;     // a ledge: don't climb it
        Velocity = FVector::ZeroVector;
        GroundZ = OriginLoc.Z;
    }

    const float NewZ = (GroundZ > OriginLoc.Z)
        ? FMath::FInterpTo(OriginLoc.Z, GroundZ, DeltaTime, StepSmoothing)   // ease up steps
        : FMath::Max(GroundZ, OriginLoc.Z - 400.f * DeltaTime - 1.f);        // follow downhill
    Move.Z = NewZ - OriginLoc.Z;
    UpdatedComponent->AddWorldOffset(Move, false);

    StepAccum += FVector(Move.X, Move.Y, 0.f).Size();
    if (StepAccum >= StepLengthCm)
    {
        StepAccum = 0.f;
        OnFootstep.Broadcast(bInWater || GroundZ < CachedSurfaceZ);
    }

    bGrounded = true;
    bIsFloating = false;
    BobWeight = 0.f;
    LastBobOffset = 0.f;
    UpdateComponentVelocity();

    SwimDebug::Screen(SwimDebug::MsgKey::Swim, FColor::Green,
        FString::Printf(TEXT("Swim: WALKING | speed %.0f cm/s | floor %.0f | %.0f FPS"),
                        Velocity.Size2D(), GroundZ, 1.f / DeltaTime));
}

void USwimMovementComponent::Jump()
{
    if (bInWater) return;
    if (!bGrounded && !bIsFloating && !bWalking) return;   // only jump from the ground or the surface
    Velocity.Z = JumpVelocity;
    bWalking = false;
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

    if (const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this))
    {
        SpeedMultiplier = Progress->GetSpeedMultiplier();
        DragMultiplier = Progress->GetDragMultiplier();
        StrokeMultiplier = Progress->GetStrokeMultiplier();
    }

#if !UE_BUILD_SHIPPING
    if (bDevFly)
    {
        const FVector FlyIn = ConsumeInputVector().GetClampedToMaxSize(1.f);
        Velocity = FlyIn * GetDevFlySpeed();
        if (!FlyIn.IsNearlyZero()) UpdatedComponent->AddWorldOffset(Velocity * DeltaTime, false, nullptr, ETeleportType::TeleportPhysics);
        return;
    }
#endif

    UpdateBodyRotation(DeltaTime);

    // Rough water: a slowly turning current pushes the diver about, and a swell lifts and drops them
    if (UWaterAtmosphereSubsystem::SeaState > 0.05f && bInWater)
    {
        const float T = GetWorld()->GetTimeSeconds();
        const FVector Push(FMath::Cos(T * 0.13f), FMath::Sin(T * 0.13f + 0.7f), 0.f);
        const float Gust = 0.65f + 0.35f * FMath::Sin(T * 0.41f);
        AddStrokeImpulse((Push * 85.f * Gust + FVector(0.f, 0.f, 22.f * FMath::Sin(T * 0.9f))) * UWaterAtmosphereSubsystem::SeaState * DeltaTime, /*bFromHands=*/false);
    }

    // All water logic works from the probe point (the body), not from the pawn's root
    FVector Start = GetProbeLocation();
    KeepInsideZone(Start);
    Start = GetProbeLocation();
    FVector Input = ConsumeInputVector().GetClampedToMaxSize(1.f);
    UpdateScooter(DeltaTime, Input);
    GraceRemaining = FMath::Max(GraceRemaining - DeltaTime, 0.f);
    SurfaceDiveCharge = FMath::Max(SurfaceDiveCharge - DiveChargeDecay * DeltaTime, 0.f);
    UpdateWaterState(Start, Input);
    if (!bInWater && bIsFloating && !bWalking && TurnPitchInput > 0.f && GetBodyTilt() > 45.f)
    {
        SetInWater(true, /*bDeliberateDive=*/true);
    }

    // ---- Standing / walking on land (and wading through shallows) ----
    bWadeAvailable = false;
    bool bWadeIntent = false;
    if (bEnableWalking && bInWater && !bPulseActive)
    {
        // Shallow water with walkable seabed below: the stick can wade us down and out
        const float OriginZ = UpdatedComponent->GetComponentLocation().Z;
        float WGround = 0.f;
        if (FindGround(Start, OriginZ + MaxStepUp + 20.f, OriginZ - WadeReachCm, WGround) && CanStandOn(WGround))
        {
            bWadeAvailable = true;
            bWadeIntent = (bWalking || !Input.IsNearlyZero()) && GetBodyTilt() < 10.f;
            if (!bWadeIntent && !Input.IsNearlyZero() && TurnPitchInput == 0.f && GetBodyTilt() >= 10.f)
            {
                const FVector Axis = FVector::CrossProduct(UpdatedComponent->GetUpVector(), FVector::UpVector).GetSafeNormal();
                if (!Axis.IsNearlyZero()) RotateAboutHead(FQuat(Axis, FMath::DegreesToRadians(FMath::Min(GetBodyTilt(), UprightSpeed * DeltaTime))));
            }
        }
    }
    if (bEnableWalking && (!bInWater || bWadeIntent) && !bPulseActive)
    {
        const float OriginZ = UpdatedComponent->GetComponentLocation().Z;
        float GroundZ = 0.f;
        const float Top = OriginZ + (bWalking ? MaxStepUp + 20.f : ProbeHeightCm);
        // A long frame (level-load hitch) can drop the body further than the 60 cm window: widen it by the fall distance
        const float FallDist = FMath::Max(-Velocity.Z, 0.f) * DeltaTime;
        const float Bottom = OriginZ - (bWalking ? MaxStepUp * 2.f : (bWadeIntent ? WadeReachCm : 60.f + FallDist));
        const bool bGround = FindGround(Start, Top, Bottom, GroundZ) && CanStandOn(GroundZ);

        if (bWalking && !bGround)
        {
            bWalking = false;                       // walked off a drop or into deep water
        }
        else if (!bWalking && bGround && bWadeIntent && OriginZ > GroundZ + MaxStepUp)
        {
            // Wading in: sink gently to the seabed, then start walking
            UpdatedComponent->AddWorldOffset(FVector(0.f, 0.f, -FMath::Min(200.f * DeltaTime, OriginZ - GroundZ - MaxStepUp * 0.5f)), false);
            Velocity = FVector::ZeroVector;
            return;
        }
        else if (!bWalking && bGround && (bWadeIntent || Velocity.Z <= 0.f) && OriginZ <= GroundZ + (bWadeIntent ? MaxStepUp : 5.f) + (bHeadCollision ? HeadRadius : 0.f) + FallDist)   // head push-back can hold us a head-radius above the floor when the camera is low
        {
            bWalking = true;                        // landed, or waded/climbed out of the water
            bGrounded = true;
            bIsFloating = false;
            Velocity.Z = 0.f;
            ExitDampRemaining = 0.f;
        }

        if (bWalking)
        {
            TickWalking(Start, Input, DeltaTime);
            ResolveHead(DeltaTime);
            return;
        }
    }
    else
    {
        bWalking = false;
    }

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
    else if (bIsFloating && !bInWater && !Input.IsNearlyZero())
    {
        // Treading water at the surface: the stick glides you along it
        Delta = IntegrateSegment(FVector::ZeroVector, DeltaTime);
        const FVector Target(Input.X * SurfaceMoveSpeed, Input.Y * SurfaceMoveSpeed, 0.f);
        const float Blend = 1.f - FMath::Exp(-6.f * DeltaTime);
        Velocity.X = FMath::Lerp(Velocity.X, Target.X, Blend);
        Velocity.Y = FMath::Lerp(Velocity.Y, Target.Y, Blend);
        Delta.X = Velocity.X * DeltaTime;
        Delta.Y = Velocity.Y * DeltaTime;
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

    ResolveHead(DeltaTime);

    SwimDebug::Screen(SwimDebug::MsgKey::Swim, bInWater ? FColor::Cyan : FColor::Yellow,
        FString::Printf(TEXT("Swim: %s | speed %.0f cm/s | drag k=%.2f | %.0f FPS"),
                        bInWater ? TEXT("IN WATER") : (bIsFloating ? TEXT("FLOATING") : TEXT("AIR")),
                        Velocity.Size(), CurrentDrag, 1.f / DeltaTime));
}

// Head collision: sweep a small sphere from the body (always outside geometry, it is swept every move) to the headset.
// A hit means the head is in or behind a surface, so the whole pawn is pushed back along that line until the head
// sits at the contact. Whatever can't be resolved (walking keeps its height, or the body is blocked) fades the view.
void USwimMovementComponent::ResolveHead(float DeltaTime)
{
    float TargetFade = 0.f;
    const USceneComponent* Head = WaterProbe.Get();
    UWorld* World = GetWorld();

    if (bHeadCollision && Head && World && UpdatedComponent && PawnOwner)
    {
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SwimHead), false, PawnOwner);
        TArray<AActor*> Attached;
        PawnOwner->GetAttachedActors(Attached, true, true);   // the held photo camera etc.
        Params.AddIgnoredActors(Attached);

        const FVector Body = GetProbeLocation();
        const FVector HeadLoc = Head->GetComponentLocation();
        FHitResult Hit;
        if (!HeadLoc.Equals(Body, 0.5f) &&
            World->SweepSingleByChannel(Hit, Body, HeadLoc, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(HeadRadius), Params) &&
            !Hit.bStartPenetrating)
        {
            const FVector Safe = Hit.Location + Hit.Normal * 0.5f;   // sphere centre at contact, a hair out
            const FVector Wanted = Safe - HeadLoc;
            FVector Push = Wanted;
            if (bWalking) Push.Z = 0.f;                               // the floor snap owns our height while walking

            FVector Applied = FVector::ZeroVector;
            if (!Push.IsNearlyZero())
            {
                FHitResult BodyHit;
                Applied = (bSweepProbe) ? ResolveProbeMove(Body, Push, BodyHit) : Push;
                UpdatedComponent->AddWorldOffset(Applied, false);
                if (FVector::DotProduct(Velocity, Hit.Normal) < 0.f)
                {
                    Velocity = FVector::VectorPlaneProject(Velocity, Hit.Normal);   // stop pushing into it
                }
            }

            const float Remaining = (Wanted - Applied).Size();
            if (HeadFadeDepth > 0.f && Remaining > 1.f)
            {
                TargetFade = FMath::Clamp(Remaining / HeadFadeDepth, 0.f, 1.f);
            }
        }
    }

    HeadFade = FMath::FInterpTo(HeadFade, TargetFade, DeltaTime, HeadFadeSpeed);
    if (HeadFade < 0.01f && TargetFade == 0.f) HeadFade = 0.f;

    // Drive the camera fade only while we need it, so we never fight DiveTravel's level fade
    const APlayerController* PC = Cast<APlayerController>(PawnOwner ? PawnOwner->GetController() : nullptr);
    if (PC && PC->PlayerCameraManager)
    {
        if (HeadFade > 0.f)
        {
            PC->PlayerCameraManager->SetManualCameraFade(HeadFade, FLinearColor::Black, false);
            bHeadFadeActive = true;
        }
        else if (bHeadFadeActive)
        {
            PC->PlayerCameraManager->StopCameraFade();
            bHeadFadeActive = false;
        }
    }
}

void USwimMovementComponent::UpdateScooter(float DeltaTime, FVector& Input)
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const float Battery = ScooterSeconds * (Progress ? Progress->GetScooterBatteryMultiplier() : 1.f);
    const float Boost = ScooterBoost * (Progress ? Progress->GetScooterBoostMultiplier() : 1.f);
    const float Recharge = ScooterRechargeRate * (Progress ? Progress->GetScooterRechargeMultiplier() : 1.f);
    EffScooterSeconds = Battery;
    if (ScooterCharge < 0.f) ScooterCharge = Battery;
    ScooterCharge = FMath::Min(ScooterCharge, Battery);

    bool bWant = false;
    if (Progress && Progress->HasScooter() && bInWater && ScooterCharge > 0.f)
    {
        if (const APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr)
        {
            // Holding the scooter with its trigger down pulls you where it points (Shift on desktop: along your gaze)
            FVector Thrust;
            const UDiveGearComponent* Gear = PawnOwner->FindComponentByClass<UDiveGearComponent>();
            if (Gear && Gear->GetScooterThrust(Thrust))
            {
                bWant = true;
                Input = Thrust;
            }
            else if (PC->IsInputKeyDown(EKeys::LeftShift) && PC->PlayerCameraManager)
            {
                bWant = true;
                Input = PC->PlayerCameraManager->GetCameraRotation().Vector();
            }
        }
    }

    bScooterActive = bWant;
    if (bWant)
    {
        ScooterCharge = FMath::Max(0.f, ScooterCharge - DeltaTime);
        SpeedMultiplier *= Boost;
    }
    else
    {
        ScooterCharge = FMath::Min(Battery, ScooterCharge + Recharge * DeltaTime);
    }
}

void USwimMovementComponent::AddStrokeImpulse(const FVector& InDeltaVelocity, bool bFromHands)
{
    const FVector DeltaVelocity = bFromHands ? InDeltaVelocity * StrokeMultiplier : InDeltaVelocity;
    if (bInWater)
    {
        Velocity = (Velocity + DeltaVelocity).GetClampedToMaxSize(MaxSwimSpeed * SpeedMultiplier);
        return;
    }

    // Airborne, walking, or outside every zone: strokes do nothing
    if (!bIsFloating || bWalking) return;

    // At the surface: paddle sideways only, because the surface holds you up
    FVector Flat(Velocity.X + DeltaVelocity.X, Velocity.Y + DeltaVelocity.Y, 0.f);
    Flat = Flat.GetClampedToMaxSize(MaxSwimSpeed * SpeedMultiplier);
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

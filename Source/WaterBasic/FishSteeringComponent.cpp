#include "FishSteeringComponent.h"
#include "FishBase.h"
#include "FishSpeciesData.h"
#include "ZoneSubsystem.h"
#include "FishRegistrySubsystem.h"
#include "BreathSubsystem.h"
#include "ProgressionSubsystem.h"
#include "SwimMovementComponent.h"
#include "SwimDebug.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Stats/Stats.h"
#include "Components/StaticMeshComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogFishSteering, Log, All);

// Console: stat Fish  -> how long steering and the avoidance sweeps take per frame (Step 5)
DECLARE_STATS_GROUP(TEXT("Fish"), STATGROUP_Fish, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("Steering tick"), STAT_FishSteeringTick, STATGROUP_Fish);
DECLARE_CYCLE_STAT(TEXT("Avoid sweep"), STAT_FishAvoidSweep, STATGROUP_Fish);
DECLARE_DWORD_COUNTER_STAT(TEXT("Avoid sweeps"), STAT_FishAvoidSweepCount, STATGROUP_Fish);

UFishSteeringComponent::UFishSteeringComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UFishSteeringComponent::BeginPlay()
{
    Super::BeginPlay();

    Fish = Cast<AFishBase>(GetOwner());
    HomeLocation = GetOwner()->GetActorLocation();

    // Spread neighbour searches across frames: 100 fish at 5 Hz should be ~20 searches per tick, not 100 every 12th
    NeighborTimer = FMath::FRandRange(0.f, NeighborUpdateInterval);
    AvoidTimer = FMath::FRandRange(0.f, AvoidProbeInterval);     // same idea for the avoidance sweeps

    // Start already moving forward at cruise speed, so fish don't all accelerate from a standstill
    if (const UFishSpeciesData* Species = Fish.IsValid() ? Fish->GetSpecies() : nullptr)
    {
        Velocity = GetOwner()->GetActorForwardVector() * Species->MaxSpeed * Species->CruiseSpeedFraction;
    }
}

void UFishSteeringComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    SCOPE_CYCLE_COUNTER(STAT_FishSteeringTick);

    const UFishSpeciesData* Species = Fish.IsValid() ? Fish->GetSpecies() : nullptr;
    if (!Species || DeltaTime <= 0.f) return;

    const FVector Location = GetOwner()->GetActorLocation();

    // Step 5: far from the diver, tick less often
    UpdateTickRate(Location);

    // ---- behaviours (each a desired velocity) ----
    if (Species->bSchools)
    {
        UpdateNeighbors(*Species, Location, DeltaTime);
    }
    else if (Neighbors.Num() > 0)
    {
        Neighbors.Reset();
    }

    const bool bHostile = Species->IsHostile();
    const FVector FleeDesired = bHostile ? FVector::ZeroVector : ComputeFlee(*Species, Location, DeltaTime);
    if (bHostile) bFleeing = false;
    const FVector HostileDesired = bHostile ? ComputeHostile(*Species, Location, DeltaTime) : FVector::ZeroVector;
    const FVector WanderDesired = ComputeWander(*Species, Location, DeltaTime);
    FVector Sep, Align, Coh;
    const FVector SchoolDesired = ComputeSchool(*Species, Location, Sep, Align, Coh);
    const FVector AvoidVel = ComputeAvoid(*Species, Location, DeltaTime);

    // ---- blend: weighted sum, then cap at the species' top speed ----
    // In a school, the group (alignment + cohesion) decides where to go and each fish's own wander is turned down.
    // While fleeing, wander is turned almost off so it can't drag the fish back toward the diver.
    float WanderScale = Neighbors.Num() > 0 ? Species->SchoolWanderScale : 1.f;
    if (bFleeing) WanderScale = 0.1f;
    // Personal space: steer out of the diver's way even when they drift in too slowly to scare the fish
    FVector SpaceDesired = FVector::ZeroVector;
    const UFishRegistrySubsystem* SpaceRegistry = GetWorld() ? GetWorld()->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    const bool bHaveHead = SpaceRegistry && SpaceRegistry->HasPlayerView();
    const FVector HeadLoc = bHaveHead ? SpaceRegistry->GetPlayerViewLocation() : FVector::ZeroVector;
    const float Size = GetFishRadius();
    if (bHaveHead && PersonalSpace > 0.f && !bHostile)
    {
        const FVector Away = Location - HeadLoc;
        const float Dist = Away.Size();
        const float Range = PersonalSpace + Size;
        if (Dist < Range)
        {
            const FVector Dir = Dist > 1.f ? Away / Dist : GetOwner()->GetActorRightVector();
            SpaceDesired = Dir * Species->MaxSpeed * (1.f - Dist / Range);
        }
    }

    FVector Desired = FleeDesired * FleeWeight + WanderDesired * WanderWeight * WanderScale + SchoolDesired
                    + AvoidVel * AvoidWeight + SpaceDesired * PersonalSpaceWeight;
    if (bHostile)
    {
        // A hostile fish ignores the diver's personal space and its schoolmates: patrol = wander, otherwise the state machine drives
        const FVector Base = (HState == EHostileState::Patrol) ? WanderDesired * WanderWeight : HostileDesired * 3.f;
        const float AvoidScale = (HState == EHostileState::Charge) ? 0.6f : 1.f;     // a charge pushes harder past rocks
        Desired = Base + AvoidVel * AvoidWeight * AvoidScale;
    }
    Desired = Desired.GetClampedToMaxSize(Species->MaxSpeed * ((bHostile && HState == EHostileState::Charge) ? FMath::Max(1.f, Species->ChargeSpeedFraction) : 1.f));

    float TurnMultiplier = 1.f;
    if (bHostile && (HState == EHostileState::Charge || HState == EHostileState::Warn)) TurnMultiplier = FleeTurnRateMultiplier;
    if (bFleeing)  TurnMultiplier = FMath::Max(TurnMultiplier, FleeTurnRateMultiplier);
    if (bAvoidHit) TurnMultiplier = FMath::Max(TurnMultiplier, AvoidTurnRateMultiplier);
    ApplySteering(*Species, Desired, DeltaTime, TurnMultiplier);

    // Hard clearance: never let the fish sit inside the diver's head, whatever the steering managed
    if (bHaveHead && MinHeadClearance > 0.f && !bHostile)
    {
        const FVector Now = GetOwner()->GetActorLocation();
        const FVector Away = Now - HeadLoc;
        const float Dist = Away.Size();
        const float MinDist = MinHeadClearance + Size;
        if (Dist < MinDist)
        {
            const FVector Dir = Dist > 1.f ? Away / Dist : GetOwner()->GetActorRightVector();
            GetOwner()->SetActorLocation(HeadLoc + Dir * MinDist);
        }
    }

    // Swim animation follows the speed; far fish (LOD tier 2) stop wiggling
    if (Fish.IsValid())
    {
        Fish->UpdateSwimAnimation(Velocity.Size(), LODTier >= 2);
    }

    if (SwimDebug::IsEnabled())
    {
        DrawDebug(Location, WanderDesired, FleeDesired, Sep, Align, Coh, AvoidVel);
    }
}

// ------------------------------------------------------------------ Wander

FVector UFishSteeringComponent::ComputeWander(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime)
{
    TimeOnTarget += DeltaTime;

    const bool bArrived = bHasTarget && FVector::DistSquared(Location, WanderTarget) < FMath::Square(ArriveRadius);
    if (!bHasTarget || bArrived || TimeOnTarget > MaxTimePerTarget)
    {
        FVector NewTarget;
        bHasTarget = PickWanderTarget(Species, NewTarget);
        WanderTarget = bHasTarget ? NewTarget : HomeLocation;     // nothing valid nearby: head home
        bHasTarget = true;
        // Random patience, so a group of fish doesn't all retarget on the same frame
        TimeOnTarget = FMath::FRandRange(0.f, 0.3f * MaxTimePerTarget);

        // The fish that decides first leads: its schoolmates take the same target, so the school
        // heads somewhere together instead of each fish pulling toward its own point and splitting up
        for (const TWeakObjectPtr<AFishBase>& Weak : Neighbors)
        {
            if (AFishBase* Mate = Weak.Get())
            {
                if (Mate->Steering) Mate->Steering->AdoptWanderTarget(WanderTarget);
            }
        }
    }

    const FVector ToTarget = WanderTarget - Location;
    const float Distance = ToTarget.Size();
    const float Cruise = Species.MaxSpeed * Species.CruiseSpeedFraction;

    // "Arrive": full cruise speed far away, easing to 30% inside SlowRadius
    const float Speed = Cruise * FMath::Lerp(0.3f, 1.f, FMath::Clamp(Distance / SlowRadius, 0.f, 1.f));
    return ToTarget.GetSafeNormal() * Speed;
}

bool UFishSteeringComponent::PickWanderTarget(const UFishSpeciesData& Species, FVector& OutTarget) const
{
    const float DepthLo = FMath::Min(Species.PreferredDepthMin, Species.PreferredDepthMax);
    const float DepthHi = FMath::Max(Species.PreferredDepthMin, Species.PreferredDepthMax);

    for (int32 Attempt = 0; Attempt < 10; ++Attempt)
    {
        // Uniform over a disc around home (sqrt keeps it from bunching in the middle)
        const float Angle = FMath::FRandRange(0.f, 2.f * PI);
        const float Radius = Species.WanderRadius * FMath::Sqrt(FMath::FRand());
        FVector P = HomeLocation + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f);

        bool bOverZone = false;
        const float SurfaceZ = GetSurfaceZAt(P, bOverZone);
        if (!bOverZone) continue;                                   // stay inside the water zone

        P.Z = SurfaceZ - FMath::FRandRange(DepthLo, DepthHi);       // inside the depth band
        if (!IsClearOfSeabed(P, Species.MinHeightAboveSeabed)) continue;   // not in the sand, a rock, or on land

        OutTarget = P;
        return true;
    }
    return false;
}

float UFishSteeringComponent::GetSurfaceZAt(const FVector& Point, bool& bOverZone) const
{
    bOverZone = false;
    if (const UWorld* World = GetWorld())
    {
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            FWaterSample Water;
            if (Zones->QueryWater(Point, Water))
            {
                bOverZone = true;
                return Water.SurfaceZ;
            }
        }
    }
    return Fish.IsValid() ? Fish->FallbackSurfaceZ : 0.f;
}

bool UFishSteeringComponent::IsClearOfSeabed(const FVector& Point, float Clearance) const
{
    // Same test the spawner uses: one Visibility trace from high above down to Clearance below the point.
    // Any blocking hit = buried, on land, or too close to the bottom.
    UWorld* World = GetWorld();
    if (!World) return false;

    FCollisionQueryParams Params(SCENE_QUERY_STAT(FishWanderSeabed), false, GetOwner());
    if (const APlayerController* PC = World->GetFirstPlayerController())
    {
        if (const APawn* Pawn = PC->GetPawn()) Params.AddIgnoredActor(Pawn);
    }
    FHitResult Hit;
    return !World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 20000.f),
                                            Point - FVector(0.f, 0.f, Clearance), ECC_Visibility, Params);
}

// ------------------------------------------------------------------ Flee

FVector UFishSteeringComponent::ComputeFlee(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime)
{
    const UWorld* World = GetWorld();
    const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    if (!Registry || !Registry->HasPlayerView())
    {
        bFleeing = false;
        return FVector::ZeroVector;
    }

    const FVector Away = Location - Registry->GetPlayerViewLocation();
    const float Distance = Away.Size();
    const FVector AwayDir = Distance > 1.f ? Away / Distance : GetOwner()->GetActorForwardVector();

    // CLOSING speed, not raw speed: a diver racing past sideways is less alarming than one coming straight at you
    const float Closing = FVector::DotProduct(Registry->GetPlayerViewVelocity(), -AwayDir);
    // Rebreather: no bubbles, so fish notice the diver later
    const UProgressionSubsystem* Prog = UProgressionSubsystem::Get(this);
    const float Quiet = Prog ? Prog->GetFishWarinessMultiplier() : 1.f;
    const float FleeDist = Species.FleeDistance * Quiet;
    const float WaryDist = Species.WarinessDistance * Quiet;
    bool bThreat = Distance < FleeDist && Closing > Species.FleeSpeedThreshold;
    // Wary fish (the rare ones) bolt at any approach inside WarinessDistance; only a diver hovering still is safe
    if (!bThreat && WaryDist > 0.f && Distance < WaryDist && Closing > Species.WarinessSpeed)
    {
        bThreat = true;
    }

    // Startle spreads through a school: if a nearby schoolmate is fleeing and the diver isn't far, flee too.
    // (A fish only reacts to a mate that is ALREADY fleeing, so this ripples outward over a few frames.)
    if (!bThreat && !bFleeing && Neighbors.Num() > 0 && Distance < Species.FleeDistance * StartleSpreadRange)
    {
        bThreat = AnySchoolmateFleeing();
    }

    if (bThreat)
    {
        bFleeing = true;
        FleeTimer = Species.FleeTime;             // still being chased: keep refreshing the timer
    }
    else if (bFleeing)
    {
        FleeTimer -= DeltaTime;
        // Calm down only when the timer has run out AND the diver is well beyond the scare distance
        if (FleeTimer <= 0.f && Distance > FMath::Max(FleeDist, WaryDist) * CalmDistanceMultiplier)
        {
            bFleeing = false;
            bHasTarget = false;                   // pick a fresh wander target instead of heading back to the old one
        }
    }
    if (!bFleeing) return FVector::ZeroVector;

    // Escape mostly sideways/forward rather than straight up or down, then nudge back toward the depth band
    // so a fleeing fish doesn't burst out of the water or bury itself
    FVector Dir = FVector(AwayDir.X, AwayDir.Y, AwayDir.Z * 0.3f).GetSafeNormal();
    if (Fish.IsValid())
    {
        const float Depth = Fish->GetDepthCm();
        const float Lo = FMath::Min(Species.PreferredDepthMin, Species.PreferredDepthMax);
        const float Hi = FMath::Max(Species.PreferredDepthMin, Species.PreferredDepthMax);
        if (Depth < Lo) Dir.Z -= 0.5f;          // too shallow: dive a little while fleeing
        else if (Depth > Hi) Dir.Z += 0.5f;     // too deep: rise a little
        Dir.Normalize();
    }
    return Dir * Species.MaxSpeed;               // full speed
}

// ------------------------------------------------------------------ Hostile

FVector UFishSteeringComponent::ComputeHostile(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime)
{
    const UWorld* World = GetWorld();
    UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    if (!Registry || !Registry->HasPlayerView())
    {
        HState = EHostileState::Patrol;
        return FVector::ZeroVector;
    }

    const FVector Head = Registry->GetPlayerViewLocation();
    const FVector ToHead = Head - Location;
    const float Dist = ToHead.Size();
    const FVector DirToHead = Dist > 1.f ? ToHead / Dist : GetOwner()->GetActorForwardVector();

    HStateTimer -= DeltaTime;
    BiteCooldown -= DeltaTime;

    // The diver's depth decides whether they are fair game (checked a few times a second, it is a zone query)
    HostileCheckTimer -= DeltaTime;
    if (HostileCheckTimer <= 0.f)
    {
        HostileCheckTimer = 0.25f;
        float PlayerDepth = 0.f;
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            FWaterSample Water;
            if (Zones->QueryWater(Head, Water)) PlayerDepth = Water.DepthCm;
        }
        const float Lo = Species.AggroDepthMin;
        const float Hi = Species.AggroDepthMax > 0.f ? Species.AggroDepthMax : TNumericLimits<float>::Max();
        bPlayerInBand = PlayerDepth >= Lo && PlayerDepth <= Hi;
    }

    const float HomeToHead = FVector::Dist(HomeLocation, Head);
    const float Leash = Species.WanderRadius * Species.LeashMultiplier + Species.AggroRange * 0.5f;
    const bool bHunter = Species.Temperament == EFishTemperament::Hunter;
    const float Size = GetFishRadius();

    auto Away = [&]() { return FVector(-DirToHead.X, -DirToHead.Y, -DirToHead.Z * 0.4f).GetSafeNormal(); };

    switch (HState)
    {
    case EHostileState::Patrol:
    {
        const bool bCanSee = bPlayerInBand && Dist < Species.AggroRange;
        // A patroller only defends its patch; a hunter comes from anywhere
        const bool bInTerritory = bHunter || HomeToHead < Leash;
        if (bCanSee && bInTerritory && BiteCooldown <= 0.f)
        {
            HState = EHostileState::Warn;
            HStateTimer = Species.WarnSeconds;
        }
        return FVector::ZeroVector;
    }
    case EHostileState::Warn:
    {
        Registry->ReportThreat(Species.GetLabel());
        if (!bPlayerInBand || Dist > Species.LoseInterestRange)
        {
            HState = EHostileState::Patrol;
            bHasTarget = false;
            return FVector::ZeroVector;
        }
        if (HStateTimer <= 0.f)
        {
            HState = EHostileState::Charge;
            HStateTimer = 12.f;       // a charge lasts at most this long
        }
        // Turn to face the diver and creep in slowly: the player's cue to back off or surface
        return DirToHead * Species.MaxSpeed * 0.2f;
    }
    case EHostileState::Charge:
    {
        Registry->ReportThreat(Species.GetLabel());
        const bool bLost = !bPlayerInBand || Dist > Species.LoseInterestRange || HStateTimer <= 0.f;
        const bool bOverstretched = !bHunter && HomeToHead > Leash * 1.6f;
        if (bLost || bOverstretched)
        {
            HState = EHostileState::Retreat;
            HStateTimer = 3.f;
            return Away() * Species.MaxSpeed * 0.5f;
        }
        if (Dist < Species.BiteReach + Size)
        {
            Bite(Species, Location, Head);
            HState = EHostileState::Retreat;
            HStateTimer = Species.RetreatSeconds;
            BiteCooldown = Species.BiteCooldownSeconds;
            return Away() * Species.MaxSpeed;
        }
        // Aim a little ahead of a moving diver
        const FVector Lead = Head + Registry->GetPlayerViewVelocity() * FMath::Clamp(Dist / FMath::Max(1.f, Species.MaxSpeed), 0.f, 0.6f);
        return (Lead - Location).GetSafeNormal() * Species.MaxSpeed * Species.ChargeSpeedFraction;
    }
    case EHostileState::Retreat:
    {
        if (HStateTimer <= 0.f && Dist > Species.AggroRange * 0.5f)
        {
            HState = EHostileState::Patrol;
            bHasTarget = false;
            return FVector::ZeroVector;
        }
        // Away from the diver, bending back toward home
        FVector Dir = Away();
        if (!bHunter)
        {
            const FVector ToHome = (HomeLocation - Location).GetSafeNormal();
            Dir = (Dir + ToHome * 0.6f).GetSafeNormal();
        }
        return Dir * Species.MaxSpeed * 0.8f;
    }
    }
    return FVector::ZeroVector;
}

void UFishSteeringComponent::Bite(const UFishSpeciesData& Species, const FVector& Location, const FVector& HeadLoc)
{
    UWorld* World = GetWorld();
    if (!World) return;

    if (UBreathSubsystem* Breath = World->GetSubsystem<UBreathSubsystem>())
    {
        Breath->Drain(Species.BiteBreathSeconds * (UProgressionSubsystem::Get(this) ? UProgressionSubsystem::Get(this)->GetBiteMultiplier() : 1.f), FString::Printf(TEXT("%s bite"), *Species.GetLabel()));
    }

    APlayerController* PC = World->GetFirstPlayerController();
    if (PC)
    {
        if (APawn* Pawn = PC->GetPawn())
        {
            if (USwimMovementComponent* Swim = Pawn->FindComponentByClass<USwimMovementComponent>())
            {
                const FVector Dir = (HeadLoc - Location).GetSafeNormal();
                Swim->AddStrokeImpulse(Dir * Species.BiteKnockback, /*bFromHands=*/false);
            }
        }
        PC->PlayDynamicForceFeedback(1.f, 0.35f, true, true, true, true);
    }
    UE_LOG(LogFishSteering, Log, TEXT("%s bit the diver: -%.0f s air"), *Species.GetLabel(), Species.BiteBreathSeconds);
}

// ------------------------------------------------------------------ School

void UFishSteeringComponent::AdoptWanderTarget(const FVector& Target)
{
    if (bFleeing) return;                         // a scared fish isn't taking directions
    WanderTarget = Target;
    bHasTarget = true;
    TimeOnTarget = FMath::FRandRange(0.f, 0.3f * MaxTimePerTarget);
}

void UFishSteeringComponent::UpdateNeighbors(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime)
{
    NeighborTimer -= DeltaTime;
    if (NeighborTimer > 0.f) return;
    NeighborTimer += FMath::Max(NeighborUpdateInterval, 0.f);

    Neighbors.Reset();
    const UWorld* World = GetWorld();
    const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    if (!Registry) return;

    TArray<AFishBase*> Nearby;                     // reused buffer would be nicer; 5 Hz makes this fine
    Registry->GetFishNear(Location, Species.SchoolRadius, Nearby);

    // Same species only, not ourselves; keep the nearest MaxNeighbors
    TArray<TPair<float, AFishBase*>> Candidates;
    for (AFishBase* Other : Nearby)
    {
        if (Other && Other != GetOwner() && Other->GetSpecies() == &Species)
        {
            Candidates.Emplace(FVector::DistSquared(Location, Other->GetActorLocation()), Other);
        }
    }
    Candidates.Sort([](const TPair<float, AFishBase*>& A, const TPair<float, AFishBase*>& B) { return A.Key < B.Key; });
    const int32 Count = FMath::Min(Candidates.Num(), Species.MaxNeighbors);
    for (int32 i = 0; i < Count; ++i)
    {
        Neighbors.Add(Candidates[i].Value);
    }
}

FVector UFishSteeringComponent::ComputeSchool(const UFishSpeciesData& Species, const FVector& Location,
                                              FVector& OutSep, FVector& OutAlign, FVector& OutCoh) const
{
    OutSep = OutAlign = OutCoh = FVector::ZeroVector;
    if (!Species.bSchools || Neighbors.Num() == 0) return FVector::ZeroVector;

    const float Cruise = Species.MaxSpeed * Species.CruiseSpeedFraction;
    FVector SepSum = FVector::ZeroVector, VelSum = FVector::ZeroVector, PosSum = FVector::ZeroVector;
    int32 N = 0;

    for (const TWeakObjectPtr<AFishBase>& Weak : Neighbors)
    {
        const AFishBase* Mate = Weak.Get();
        if (!Mate) continue;                       // destroyed since the last search: weak pointer makes this safe
        const FVector P = Mate->GetActorLocation();
        const FVector Away = Location - P;
        const float D = Away.Size();

        // Separation: push away, harder the closer they are (0 at SeparationDistance, 1 when touching)
        if (D < Species.SeparationDistance && D > KINDA_SMALL_NUMBER)
        {
            SepSum += (Away / D) * (1.f - D / Species.SeparationDistance);
        }
        VelSum += Mate->Steering ? Mate->Steering->GetVelocity() : FVector::ZeroVector;
        PosSum += P;
        ++N;
    }
    if (N == 0) return FVector::ZeroVector;

    // Each part is a desired velocity, like every other behaviour
    // Separation: straight away from crowding, up to full cruise speed
    OutSep = SepSum.GetClampedToMaxSize(1.f) * Cruise;
    // Alignment: match the neighbours' average heading, at cruise speed
    OutAlign = (VelSum / N).GetSafeNormal() * Cruise;
    // Cohesion: toward the neighbours' centre, stronger the further out this fish is
    const FVector ToCentre = PosSum / N - Location;
    OutCoh = ToCentre.GetSafeNormal() * Cruise * FMath::Clamp(ToCentre.Size() / Species.SchoolRadius, 0.f, 1.f);

    OutSep *= Species.SeparationWeight;
    OutAlign *= Species.AlignmentWeight;
    OutCoh *= Species.CohesionWeight;
    return OutSep + OutAlign + OutCoh;
}

bool UFishSteeringComponent::AnySchoolmateFleeing() const
{
    for (const TWeakObjectPtr<AFishBase>& Weak : Neighbors)
    {
        const AFishBase* Mate = Weak.Get();
        if (Mate && Mate->Steering && Mate->Steering->IsFleeing()) return true;
    }
    return false;
}

// ------------------------------------------------------------------ Avoid (Step 4)

FVector UFishSteeringComponent::ComputeAvoid(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime)
{
    // Throttle: between probes keep steering with the last answer
    AvoidTimer -= DeltaTime;
    if (AvoidTimer > 0.f) return AvoidDesired;
    AvoidTimer = FMath::Max(AvoidProbeInterval, 0.f);

    SCOPE_CYCLE_COUNTER(STAT_FishAvoidSweep);
    INC_DWORD_STAT(STAT_FishAvoidSweepCount);

    AvoidDesired = FVector::ZeroVector;
    bAvoidHit = false;

    UWorld* World = GetWorld();
    AActor* Owner = GetOwner();
    if (!World || !Owner) return AvoidDesired;

    // Sweep a small sphere along the current heading, as far as the fish will travel in LookAheadTime
    const float Speed = Velocity.Size();
    const FVector Dir = Speed > 1.f ? Velocity / Speed : Owner->GetActorForwardVector();
    const float Length = FMath::Max(MinLookAhead, Speed * LookAheadTime);
    LastProbeStart = Location;
    LastProbeEnd = Location + Dir * Length;

    // Visibility channel, like the seabed checks: landscape, rocks and coral block it; volumes and fish don't
    FCollisionQueryParams Params(SCENE_QUERY_STAT(FishAvoid), /*bTraceComplex=*/false, Owner);
    if (const APlayerController* PC = World->GetFirstPlayerController())
    {
        if (const APawn* Pawn = PC->GetPawn()) Params.AddIgnoredActor(Pawn);   // the diver is handled by flee
    }

    FHitResult Hit;
    if (!World->SweepSingleByChannel(Hit, LastProbeStart, LastProbeEnd, FQuat::Identity, ECC_Visibility,
                                     FCollisionShape::MakeSphere(ProbeRadius), Params))
    {
        return AvoidDesired;      // clear ahead
    }
    bAvoidHit = true;
    LastProbeHit = Hit.bStartPenetrating ? Location : Hit.Location;

    // Which way is "off the surface". Already inside something: use the push-out direction (or up).
    FVector Normal = Hit.bStartPenetrating ? Hit.Normal : Hit.ImpactNormal;
    if (Normal.IsNearlyZero()) Normal = FVector::UpVector;

    // 1 when touching, falling to 0 at the end of the look-ahead
    const float Urgency = Hit.bStartPenetrating ? 1.f : FMath::Clamp(1.f - Hit.Time, 0.f, 1.f);

    // Slide along the surface: keep the part of the heading that runs parallel to it.
    // Head-on (nothing parallel left), turn sideways instead of stalling.
    FVector Slide = Dir - Normal * FVector::DotProduct(Dir, Normal);
    if (Slide.SizeSquared() < 0.01f)
    {
        Slide = FVector::CrossProduct(Normal, FVector::UpVector);
        if (Slide.SizeSquared() < 0.01f) Slide = Owner->GetActorRightVector();   // wall straight below/above
    }
    Slide.Normalize();

    const float Cruise = Species.MaxSpeed * Species.CruiseSpeedFraction;
    AvoidDesired = (Slide + Normal * Urgency).GetSafeNormal() * FMath::Max(Cruise, Speed) * Urgency;

    // A wander target on the far side of this obstacle would keep pulling the fish into it: pick another
    if (Urgency > 0.5f && bHasTarget && !bFleeing)
    {
        const FVector ToTarget = WanderTarget - Location;
        if (FVector::DotProduct(ToTarget, Dir) > 0.f && ToTarget.SizeSquared() > FMath::Square(Hit.Distance))
        {
            bHasTarget = false;
        }
    }
    return AvoidDesired;
}

// ------------------------------------------------------------------ Performance (Step 5)

void UFishSteeringComponent::UpdateTickRate(const FVector& Location)
{
    int32 Tier = 0;
    if (bDistanceLOD)
    {
        const UWorld* World = GetWorld();
        const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
        if (Registry && Registry->HasPlayerView())
        {
            const float DistSq = FVector::DistSquared(Location, Registry->GetPlayerViewLocation());
            Tier = DistSq < FMath::Square(FullRateDistance) ? 0 : (DistSq < FMath::Square(MidRateDistance) ? 1 : 2);
        }
    }
    if (Tier == LODTier) return;

    LODTier = Tier;
    SetComponentTickInterval(Tier == 0 ? 0.f : (Tier == 1 ? MidTickInterval : FarTickInterval));
}

// ------------------------------------------------------------------ Movement

void UFishSteeringComponent::ApplySteering(const UFishSpeciesData& Species, const FVector& Desired, float DeltaTime, float TurnRateMultiplier)
{
    AActor* Owner = GetOwner();

    const float CurrentSpeed = Velocity.Size();
    const FVector CurrentDir = CurrentSpeed > 1.f ? Velocity / CurrentSpeed : Owner->GetActorForwardVector();
    const float DesiredSpeed = Desired.Size();
    const FVector DesiredDir = DesiredSpeed > 1.f ? Desired / DesiredSpeed : CurrentDir;

    // 1. Turn: rotate toward the desired heading by at most TurnRate x dt. Never snaps.
    const float MaxTurn = FMath::DegreesToRadians(Species.TurnRateDegPerSec * TurnRateMultiplier) * DeltaTime;
    const float Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(CurrentDir, DesiredDir), -1.f, 1.f));
    FVector NewDir = DesiredDir;
    if (Angle > MaxTurn)
    {
        const FQuat FullTurn = FQuat::FindBetweenNormals(CurrentDir, DesiredDir);
        NewDir = FQuat::Slerp(FQuat::Identity, FullTurn, MaxTurn / Angle).RotateVector(CurrentDir);
    }

    // 2. Keep fish mostly level: cap the climb/dive angle
    const float MaxZ = FMath::Sin(FMath::DegreesToRadians(Species.MaxPitchDeg));
    if (FMath::Abs(NewDir.Z) > MaxZ)
    {
        const FVector Flat = FVector(NewDir.X, NewDir.Y, 0.f).GetSafeNormal();
        NewDir = (Flat * FMath::Sqrt(1.f - MaxZ * MaxZ) + FVector(0.f, 0.f, FMath::Sign(NewDir.Z) * MaxZ)).GetSafeNormal();
    }

    // 3. Speed: change by at most Acceleration x dt
    // (fleeing fish accelerate as hard as they turn: a burst, not a gradual speed-up)
    const float NewSpeed = FMath::FInterpConstantTo(CurrentSpeed, DesiredSpeed, DeltaTime, Species.Acceleration * TurnRateMultiplier);
    Velocity = NewDir * NewSpeed;

    // 4. Move and face the direction of travel (pitch follows the climb, never any roll).
    //    No sweep: fish have no collision. ComputeAvoid (Step 4) steers them round obstacles instead.
    const FRotator Facing(NewDir.Rotation().Pitch, NewDir.Rotation().Yaw, 0.f);
    Owner->SetActorLocationAndRotation(Owner->GetActorLocation() + Velocity * DeltaTime, Facing);
}

// ------------------------------------------------------------------ Debug

void UFishSteeringComponent::DrawDebug(const FVector& Location, const FVector& WanderDesired, const FVector& FleeDesired,
                                       const FVector& Sep, const FVector& Align, const FVector& Coh,
                                       const FVector& AvoidDesiredVel) const
{
    UWorld* World = GetWorld();

    // Orange = avoid. The probe line is orange when it hit something (dot at the hit), grey when clear.
    DrawDebugLine(World, LastProbeStart, LastProbeEnd, bAvoidHit ? FColor::Orange : FColor(90, 90, 90), false, -1.f, 0, 0.5f);
    if (bAvoidHit)
    {
        DrawDebugPoint(World, LastProbeHit, 8.f, FColor::Orange, false, -1.f, 0);
        DrawDebugDirectionalArrow(World, Location, Location + AvoidDesiredVel, 8.f, FColor::Orange, false, -1.f, 0, 1.5f);
    }

    // School: yellow = separation, blue = alignment, magenta = cohesion; faint cyan lines to the neighbours
    if (Neighbors.Num() > 0)
    {
        if (!Sep.IsNearlyZero())   DrawDebugDirectionalArrow(World, Location, Location + Sep, 6.f, FColor::Yellow, false, -1.f, 0, 1.f);
        if (!Align.IsNearlyZero()) DrawDebugDirectionalArrow(World, Location, Location + Align, 6.f, FColor::Blue, false, -1.f, 0, 1.f);
        if (!Coh.IsNearlyZero())   DrawDebugDirectionalArrow(World, Location, Location + Coh, 6.f, FColor::Magenta, false, -1.f, 0, 1.f);
        for (const TWeakObjectPtr<AFishBase>& Weak : Neighbors)
        {
            if (const AFishBase* Mate = Weak.Get())
            {
                DrawDebugLine(World, Location, Mate->GetActorLocation(), FColor(0, 120, 140), false, -1.f, 0, 0.25f);
            }
        }
    }
    // Red = flee (only while scared)
    if (!FleeDesired.IsNearlyZero())
    {
        DrawDebugDirectionalArrow(World, Location, Location + FleeDesired, 8.f, FColor::Red, false, -1.f, 0, 1.5f);
    }
    // Thin green line to the wander target, small sphere on the target
    DrawDebugLine(World, Location, WanderTarget, FColor(0, 160, 0), false, -1.f, 0, 0.5f);
    DrawDebugSphere(World, WanderTarget, 8.f, 6, FColor(0, 160, 0), false, -1.f, 0, 0.5f);
    // Behaviour vectors drawn 1 s long (= where that behaviour wants to be in a second). Green = wander.
    DrawDebugDirectionalArrow(World, Location, Location + WanderDesired, 8.f, FColor::Green, false, -1.f, 0, 1.f);
    // White = actual velocity after turn/speed limits
    DrawDebugDirectionalArrow(World, Location, Location + Velocity, 8.f, FColor::White, false, -1.f, 0, 1.5f);
}

// ---- Console command: Fish.Perf ----
// How many fish are in each tick tier, fleeing or avoiding right now. Pair with "stat Fish" and "stat unit".
static FAutoConsoleCommandWithWorld GFishPerfCommand(
    TEXT("Fish.Perf"),
    TEXT("Counts fish per steering tick tier (full / 10 Hz / 4 Hz), plus fleeing and avoiding fish"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
        if (!Registry && GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* W = Context.World();
                if (W && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game))
                {
                    Registry = W->GetSubsystem<UFishRegistrySubsystem>();
                    if (Registry) break;
                }
            }
        }
        if (!Registry)
        {
            UE_LOG(LogFishSteering, Warning, TEXT("Fish.Perf: run it while playing (PIE)."));
            return;
        }

        TArray<AFishBase*> All;
        Registry->GetFishNear(FVector::ZeroVector, 1.0e9f, All);     // 10,000 km: every fish
        int32 Tiers[3] = { 0, 0, 0 };
        int32 Fleeing = 0, Avoiding = 0;
        for (const AFishBase* F : All)
        {
            if (!F || !F->Steering) continue;
            ++Tiers[FMath::Clamp(F->Steering->GetLODTier(), 0, 2)];
            Fleeing += F->Steering->IsFleeing() ? 1 : 0;
            Avoiding += F->Steering->IsAvoiding() ? 1 : 0;
        }
        const FString Line = FString::Printf(
            TEXT("Fish.Perf: %d fish | every frame %d, 10 Hz %d, 4 Hz %d | fleeing %d, avoiding %d. Try: stat Fish, stat unit"),
            All.Num(), Tiers[0], Tiers[1], Tiers[2], Fleeing, Avoiding);
        UE_LOG(LogFishSteering, Log, TEXT("%s"), *Line);
        if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Line);
    }));

float UFishSteeringComponent::GetFishRadius()
{
    if (FishRadius < 0.f)
    {
        FishRadius = 0.f;
        if (Fish.IsValid() && Fish->Mesh)
        {
            // Bounds already include the fish's scale; use the longest half-extent (nose to tail / 2)
            FishRadius = Fish->Mesh->Bounds.BoxExtent.GetMax();
        }
    }
    return FishRadius;
}

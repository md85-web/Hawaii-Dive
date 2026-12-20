#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FishSteeringComponent.generated.h"

class AFishBase;
class UFishSpeciesData;

UENUM()
enum class EHostileState : uint8
{
    Patrol,     // wandering its patch
    Warn,       // has noticed the diver: turns, creeps closer
    Charge,     // going for the bite
    Retreat     // after a bite, or giving up
};

// Moves a fish with steering behaviours (Reynolds-style). Each behaviour outputs a DESIRED VELOCITY;
// they are blended by weight, and the result is applied with a capped turn rate and acceleration,
// so fish curve and speed up/slow down instead of snapping.
//
// EX 15 builds the behaviours one at a time:
//   Step 1  Wander  - swim to a random point near home, inside the species' depth band, repeat   (done)
//   Step 2  Flee    - steer away from a fast, close player                                          (done)
//   Step 3  School  - separation / alignment / cohesion with nearby fish from the registry          (done)
//   Step 4  Avoid   - throttled forward sweep so fish don't swim into rocks or the seabed           (done)
//   Step 5  Perf    - distance LOD: fish far from the diver tick at 10 Hz / 4 Hz.  Measure with: stat Fish, Fish.Perf
UCLASS(ClassGroup = (Fish), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UFishSteeringComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UFishSteeringComponent();

    // ---- Wander ----

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Wander", meta = (ClampMin = "0.0"))
    float WanderWeight = 1.f;

    // Close enough to the target to pick a new one
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Wander", meta = (ClampMin = "10.0", Units = "cm"))
    float ArriveRadius = 100.f;

    // Start easing off this far from the target, so fish glide in rather than overshoot
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Wander", meta = (ClampMin = "10.0", Units = "cm"))
    float SlowRadius = 300.f;

    // Give up on a target after this long (stuck behind a rock until Step 4, or just bored)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Wander", meta = (ClampMin = "1.0", Units = "s"))
    float MaxTimePerTarget = 12.f;

    // ---- Flee ----

    // Flee is weighted heavily so a scared fish ignores its wander target
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Flee", meta = (ClampMin = "0.0"))
    float FleeWeight = 3.f;

    // Turn faster while fleeing: a startled fish whips round instead of making a lazy arc
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Flee", meta = (ClampMin = "1.0"))
    float FleeTurnRateMultiplier = 2.f;

    // Hysteresis (same idea as EX 03): scared inside FleeDistance, only calms down beyond
    // FleeDistance x this. Stops fish flickering between flee and wander at the boundary.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Flee", meta = (ClampMin = "1.0"))
    float CalmDistanceMultiplier = 1.5f;

    // ---- Personal space (keeps fish out of the diver's head) ----

    // However slowly the diver drifts in, a fish steers away inside this distance from the head (cm, plus the fish's size)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Personal Space", meta = (ClampMin = "0.0", Units = "cm"))
    float PersonalSpace = 120.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Personal Space", meta = (ClampMin = "0.0"))
    float PersonalSpaceWeight = 3.f;

    // Hard limit: the fish is moved out if it is ever closer than this to the head (cm, plus the fish's size)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Personal Space", meta = (ClampMin = "0.0", Units = "cm"))
    float MinHeadClearance = 35.f;

    // ---- School ----

    // Neighbour search rate. The registry query is the expensive part, so it runs at ~5 Hz;
    // the school forces themselves are recomputed every frame from the cached neighbours.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|School", meta = (ClampMin = "0.0", Units = "s"))
    float NeighborUpdateInterval = 0.2f;

    // A scared schoolmate within this many FleeDistances of the diver scares this fish too
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|School", meta = (ClampMin = "0.0"))
    float StartleSpreadRange = 2.5f;

    // ---- Avoid (Step 4) ----

    // Avoidance outranks everything but flee: a fish would rather not hit the rock than stay with its school
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Avoid", meta = (ClampMin = "0.0"))
    float AvoidWeight = 4.f;

    // How far ahead to look, in seconds of travel at the current speed...
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Avoid", meta = (ClampMin = "0.1", Units = "s"))
    float LookAheadTime = 1.f;

    // ...but never less than this, so a slow fish still sees the rock in front of its nose
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Avoid", meta = (ClampMin = "10.0", Units = "cm"))
    float MinLookAhead = 150.f;

    // Radius of the swept sphere, roughly half the fish's width
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Avoid", meta = (ClampMin = "1.0", Units = "cm"))
    float ProbeRadius = 15.f;

    // The sweep is the expensive part, so it runs at ~7 Hz; the result steers the fish until the next probe
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Avoid", meta = (ClampMin = "0.0", Units = "s"))
    float AvoidProbeInterval = 0.15f;

    // Turn faster while steering round something
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Avoid", meta = (ClampMin = "1.0"))
    float AvoidTurnRateMultiplier = 1.5f;

    // ---- Performance (Step 5) ----

    // Tick less often far from the diver. Movement stays correct (DeltaTime covers the gap), it's just coarser
    // where nobody can see it.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Performance")
    bool bDistanceLOD = true;

    // Closer than this: every frame
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Performance", meta = (ClampMin = "0.0", Units = "cm", EditCondition = "bDistanceLOD"))
    float FullRateDistance = 1500.f;

    // Closer than this: MidTickInterval. Beyond it: FarTickInterval.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Performance", meta = (ClampMin = "0.0", Units = "cm", EditCondition = "bDistanceLOD"))
    float MidRateDistance = 4000.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Performance", meta = (ClampMin = "0.0", Units = "s", EditCondition = "bDistanceLOD"))
    float MidTickInterval = 0.1f;     // 10 Hz

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering|Performance", meta = (ClampMin = "0.0", Units = "s", EditCondition = "bDistanceLOD"))
    float FarTickInterval = 0.25f;    // 4 Hz

    // 0 = every frame, 1 = mid rate, 2 = far rate
    UFUNCTION(BlueprintPure, Category = "Steering")
    int32 GetLODTier() const { return LODTier; }

    // The last probe hit something and the fish is steering round it
    UFUNCTION(BlueprintPure, Category = "Steering")
    bool IsAvoiding() const { return bAvoidHit; }

    // Called by a schoolmate that just chose a new wander target, so the school heads somewhere together
    void AdoptWanderTarget(const FVector& Target);

    // ---- Read-only state, handy in Blueprints and for the photo game ----

    UFUNCTION(BlueprintPure, Category = "Steering")
    int32 GetNeighborCount() const { return Neighbors.Num(); }

    UFUNCTION(BlueprintPure, Category = "Steering")
    bool IsFleeing() const { return bFleeing; }

    // Hostile fish only (Patrol / Hunter)
    EHostileState GetHostileState() const { return HState; }
    bool IsAttacking() const { return HState == EHostileState::Warn || HState == EHostileState::Charge; }

    UFUNCTION(BlueprintPure, Category = "Steering")
    FVector GetVelocity() const { return Velocity; }

    UFUNCTION(BlueprintPure, Category = "Steering")
    FVector GetWanderTarget() const { return WanderTarget; }

    UFUNCTION(BlueprintPure, Category = "Steering")
    FVector GetHomeLocation() const { return HomeLocation; }

protected:
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    // Behaviours: each returns a desired velocity (cm/s), not a force
    FVector ComputeWander(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime);
    FVector ComputeFlee(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime);
    FVector ComputeHostile(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime);
    void Bite(const UFishSpeciesData& Species, const FVector& Location, const FVector& HeadLoc);
    FVector ComputeSchool(const UFishSpeciesData& Species, const FVector& Location, FVector& OutSep, FVector& OutAlign, FVector& OutCoh) const;

    // Throttled forward sweep; between probes returns the last result
    FVector ComputeAvoid(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime);

    // Picks the tick interval from the distance to the diver (Step 5)
    void UpdateTickRate(const FVector& Location);

    // Throttled: nearest MaxNeighbors same-species fish within SchoolRadius, from the registry
    void UpdateNeighbors(const UFishSpeciesData& Species, const FVector& Location, float DeltaTime);
    bool AnySchoolmateFleeing() const;

    // Turn and speed limits: move the current velocity toward Desired, then move the actor
    void ApplySteering(const UFishSpeciesData& Species, const FVector& Desired, float DeltaTime, float TurnRateMultiplier);

    // A reachable point near home, inside the depth band, clear of the seabed. False if none found.
    bool PickWanderTarget(const UFishSpeciesData& Species, FVector& OutTarget) const;

    float GetSurfaceZAt(const FVector& Point, bool& bOverZone) const;
    bool IsClearOfSeabed(const FVector& Point, float Clearance) const;

    void DrawDebug(const FVector& Location, const FVector& WanderDesired, const FVector& FleeDesired,
                   const FVector& Sep, const FVector& Align, const FVector& Coh, const FVector& AvoidDesiredVel) const;

    TWeakObjectPtr<AFishBase> Fish;
    FVector Velocity = FVector::ZeroVector;
    FVector HomeLocation = FVector::ZeroVector;
    FVector WanderTarget = FVector::ZeroVector;
    bool bHasTarget = false;
    float TimeOnTarget = 0.f;

    bool bFleeing = false;
    float FleeTimer = 0.f;

    // Hostile state machine
    EHostileState HState = EHostileState::Patrol;
    float HStateTimer = 0.f;
    float BiteCooldown = 3.f;      // a diver arriving gets a few seconds' grace
    float HostileCheckTimer = 0.f;
    bool bPlayerInBand = false;

    TArray<TWeakObjectPtr<AFishBase>> Neighbors;
    float NeighborTimer = 0.f;

    // Avoid: last probe's result, reused until the next probe
    FVector AvoidDesired = FVector::ZeroVector;
    float AvoidTimer = 0.f;
    bool bAvoidHit = false;
    float FishRadius = -1.f;   // half the mesh's largest extent, measured once
    float GetFishRadius();
    FVector LastProbeStart = FVector::ZeroVector;
    FVector LastProbeEnd = FVector::ZeroVector;
    FVector LastProbeHit = FVector::ZeroVector;

    int32 LODTier = 0;
};

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ZoneSubsystem.generated.h"

class AZoneActor;

// One consistent answer to "where is this point relative to the water?"
struct FWaterSample
{
    AZoneActor* Zone = nullptr;     // the zone that applies (null = not over any zone)
    float SurfaceZ = 0.f;           // world Z (cm) of the surface
    float DepthCm = 0.f;            // positive = below the surface, negative = above it (cm)
    float DragCoefficient = 0.f;    // that zone's drag
};

UCLASS()
class WATERBASIC_API UZoneSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    // Only create for game worlds (PIE / standalone), not editor or preview worlds
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    void RegisterZone(AZoneActor* Zone);
    void UnregisterZone(AZoneActor* Zone);

    // Highest-priority zone containing the point; ties go to the smaller volume. Null if none.
    AZoneActor* FindZoneAt(const FVector& WorldPosition, bool bIgnoreHeight = false) const;

    // THE definition of "in a zone" for depth, swimming and the underwater effect.
    // Footprint-only (a zone's box never rules a point out by height). Fills Out and returns
    // true if the point is over a zone; otherwise Out is left empty and it returns false.
    bool QueryWater(const FVector& WorldPosition, FWaterSample& Out) const;

    // Writes every registered zone to the Output Log
    void LogZones() const;

private:
    // Weak so a destroyed zone can never leave a dangling pointer behind
    TArray<TWeakObjectPtr<AZoneActor>> Zones;
};

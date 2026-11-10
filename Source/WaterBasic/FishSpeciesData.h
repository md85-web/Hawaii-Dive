#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FishSpeciesData.generated.h"

class UStaticMesh;

UENUM(BlueprintType)
enum class EFishRarity : uint8
{
    Common,
    Uncommon,
    Rare
};

// Underwater habitat classes. Names match the landscape paint layers (Coral_LayerInfo, ...) and the
// tags the PCG fish-point branch will put on its points, so one name means the same thing everywhere.
// Land is left out on purpose: no fish spawns there.
UENUM(BlueprintType)
enum class EFishHabitat : uint8
{
    Coral,
    MacroAlgae,
    Turf,
    Sand,
    Mud,
    Artificial,     // breakwater, piers, emergent rock
    Unknown         // deep water NOAA did not map
};

// "This species uses this habitat, this much"
USTRUCT(BlueprintType)
struct FFishHabitatPreference
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat")
    EFishHabitat Habitat = EFishHabitat::Coral;

    // Relative weight: 2 means twice as likely here as in a habitat with weight 1
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat", meta = (ClampMin = "0.0"))
    float Weight = 1.f;
};

// Designer-facing tuning for one species. Make one asset per species in the Content Browser
// (Miscellaneous > Data Asset > FishSpeciesData). Nothing here needs a recompile to change.
//
// Units follow the rest of the project: cm, cm/s, and depth = surface - Z (positive = below).
UCLASS(BlueprintType)
class WATERBASIC_API UFishSpeciesData : public UDataAsset
{
    GENERATED_BODY()

public:
    // Shown on labels, in Fish.List and in spawn reports. Left empty, the asset name is used instead.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species")
    FText DisplayName;

    // DisplayName, or the asset name (e.g. DA_Fish_Manini) when DisplayName is empty
    UFUNCTION(BlueprintPure, Category = "Species")
    FString GetLabel() const;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species")
    TObjectPtr<UStaticMesh> Mesh = nullptr;

    // Each fish picks a uniform scale in this range when it spawns (1.0 = the mesh as authored)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Size", meta = (ClampMin = "0.05"))
    float MinScale = 0.9f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Size", meta = (ClampMin = "0.05"))
    float MaxScale = 1.1f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
    float MaxSpeed = 150.f;

    // Preferred depth band, measured like the dive depth: positive cm below the surface
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Depth", meta = (ClampMin = "0.0", Units = "cm"))
    float PreferredDepthMin = 100.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Depth", meta = (ClampMin = "0.0", Units = "cm"))
    float PreferredDepthMax = 1000.f;

    // A player this close (and moving fast, EX 15) scares the fish off
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Behavior", meta = (ClampMin = "0.0", Units = "cm"))
    float FleeDistance = 300.f;

    // How fast the diver must be CLOSING IN (cm/s toward this fish) to scare it. Slow, calm approaches
    // below this are tolerated, even right up close. Lower = shyer.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Behavior", meta = (ClampMin = "0.0"))
    float FleeSpeedThreshold = 100.f;

    // Once scared, keep fleeing at least this long, even if the diver stops
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Behavior", meta = (ClampMin = "0.0", Units = "s"))
    float FleeTime = 2.5f;

    // ---- Movement (EX 15) ----

    // Relaxed swimming speed as a share of MaxSpeed. Wandering uses this; fleeing uses MaxSpeed.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Movement", meta = (ClampMin = "0.05", ClampMax = "1.0"))
    float CruiseSpeedFraction = 0.35f;

    // How fast the fish can change heading. Lower = wider, lazier turns; nothing ever snaps.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Movement", meta = (ClampMin = "1.0"))
    float TurnRateDegPerSec = 120.f;

    // How fast speed changes, in cm/s per second
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Movement", meta = (ClampMin = "1.0"))
    float Acceleration = 200.f;

    // Fish swim mostly level; this caps how steeply they climb or dive
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Movement", meta = (ClampMin = "0.0", ClampMax = "89.0", Units = "deg"))
    float MaxPitchDeg = 30.f;

    // Wander targets are picked within this distance of where the fish spawned (its home patch of reef)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Movement", meta = (ClampMin = "100.0", Units = "cm"))
    float WanderRadius = 1500.f;

    // ---- Schooling (EX 15) ----

    // Swims in a school with nearby fish of the SAME species
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling")
    bool bSchools = false;

    // How far a fish looks for schoolmates
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "10.0", Units = "cm"))
    float SchoolRadius = 400.f;

    // Personal space: closer than this, schoolmates push apart. Stops the school collapsing to a point.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "1.0", Units = "cm"))
    float SeparationDistance = 60.f;

    // Only the nearest N schoolmates count (real fish watch a handful of neighbours, not the whole school)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "1", ClampMax = "16"))
    int32 MaxNeighbors = 7;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "0.0"))
    float SeparationWeight = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "0.0"))
    float AlignmentWeight = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "0.0"))
    float CohesionWeight = 1.f;

    // While in a school, each fish's own wander pull is scaled by this, so the group decides where to go
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Schooling", meta = (EditCondition = "bSchools", ClampMin = "0.0", ClampMax = "1.0"))
    float SchoolWanderScale = 0.35f;

    // ---- Swim animation (EX 15 stretch): a sine wave down the body, done in the material ----

    // Tail beats per second while hovering
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Swim Animation", meta = (ClampMin = "0.0", Units = "Hz"))
    float IdleTailBeatHz = 0.6f;

    // Tail beats per second at cruise speed. Faster than cruise (fleeing) beats proportionally faster.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Swim Animation", meta = (ClampMin = "0.0", Units = "Hz"))
    float CruiseTailBeatHz = 2.f;

    // Sideways swing of the tail tip at cruise, in the mesh's own units (cm), so it scales with the fish.
    // Hovering uses 35% of this.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Swim Animation", meta = (ClampMin = "0.0", Units = "cm"))
    float TailAmplitude = 3.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Photo")
    EFishRarity Rarity = EFishRarity::Common;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Photo", meta = (ClampMin = "0"))
    int32 BasePhotoValue = 10;

    // Only for debug text and gizmos, so species are easy to tell apart in the viewport
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Debug")
    FLinearColor DebugColor = FLinearColor(1.f, 0.6f, 0.1f);

    // ---- Spawning (EX 14 stretch / PCG) ----

    // Habitats this species is found in. Leave empty for a generalist that can spawn anywhere wet.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Spawning", meta = (TitleProperty = "Habitat"))
    TArray<FFishHabitatPreference> Habitats;

    // How common this species is compared with the others a spawner could pick
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Spawning", meta = (ClampMin = "0.0"))
    float SpawnWeight = 1.f;

    // Fish spawned together at one point. 1-1 = solitary. Schools (EX 15) want 5+.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Spawning", meta = (ClampMin = "1"))
    int32 GroupSizeMin = 1;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Spawning", meta = (ClampMin = "1"))
    int32 GroupSizeMax = 1;

    // How far group members are scattered around the spawn point
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Spawning", meta = (ClampMin = "0.0", Units = "cm"))
    float GroupRadius = 150.f;

    // Spawn points closer than this to the seabed are rejected, so fish never start inside the sand
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Species|Spawning", meta = (ClampMin = "0.0", Units = "cm"))
    float MinHeightAboveSeabed = 50.f;

    // Random scale in [MinScale, MaxScale]; safe even if a designer swaps min and max
    UFUNCTION(BlueprintCallable, Category = "Species")
    float GetRandomScale() const;

    UFUNCTION(BlueprintPure, Category = "Species")
    bool IsDepthPreferred(float DepthCm) const;

    // Weight for this habitat: 0 if the species doesn't use it, 1 for generalists (empty list)
    UFUNCTION(BlueprintPure, Category = "Species|Spawning")
    float GetHabitatWeight(EFishHabitat Habitat) const;

    UFUNCTION(BlueprintPure, Category = "Species|Spawning")
    bool UsesHabitat(EFishHabitat Habitat) const { return GetHabitatWeight(Habitat) > 0.f; }

    // Random group size in [GroupSizeMin, GroupSizeMax]; safe if they are swapped
    UFUNCTION(BlueprintCallable, Category = "Species|Spawning")
    int32 GetRandomGroupSize() const;

    // Average of GroupSizeMin and GroupSizeMax (at least 1). Spawners divide by this so that
    // SpawnWeight means "share of fish", not "share of groups".
    UFUNCTION(BlueprintPure, Category = "Species|Spawning")
    float GetAverageGroupSize() const;

#if WITH_EDITOR
    // Shows up when you save the asset or run Validate Assets
    virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};

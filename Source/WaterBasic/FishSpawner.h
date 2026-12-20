#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FishSpeciesData.h"
#include "HabitatPoints.h"
#include "FishSpawner.generated.h"

class UBoxComponent;
class AFishBase;
class UFishSpeciesData;
struct FFishSpawnRejects;

// One row of a spawner's species list
USTRUCT(BlueprintType)
struct FFishSpawnEntry
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
    TObjectPtr<UFishSpeciesData> Species = nullptr;

    // Multiplies the species' own SpawnWeight, so one spawner can favour a species
    // without changing it everywhere. 1 = use the species weight as is.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0.0"))
    float WeightMultiplier = 1.f;
};

// What a species' SpawnWeight is a share of
UENUM(BlueprintType)
enum class EFishWeightMode : uint8
{
    // Weight = share of FISH. A species with weight 5 ends up with ~5x the fish of weight 1,
    // however big its groups are. Rare stays rare and common stays common.
    PerFish,
    // Weight = share of GROUPS. Species that come in big groups get far more fish than their
    // weight suggests (the old behaviour).
    PerGroup
};

// How a spawner decides how many fish to keep
UENUM(BlueprintType)
enum class EFishCountMode : uint8
{
    // Always MaxFish, whatever the box size
    Fixed,
    // FishPer1000SqM x the box's footprint area (optionally only the part that is water), capped at MaxFish
    PerArea
};

UENUM(BlueprintType)
enum class EFishSpawnSource : uint8
{
    // Random points anywhere in the box (habitat is ignored)
    Box,
    // Habitat-tagged seabed points baked from PCG; each point only gets species that use its habitat
    BakedPCGPoints
};

// FFishSpawnPoint (one seabed point baked from PCG) now lives in HabitatPoints.h, shared with
// AWaterHabitatMap

// A box that fills itself with fish when Play starts.
//
// For each group it picks a species by weight, picks a point inside the box AND inside that
// species' depth band (depth = surface - Z, using the zone the point is over), rejects points
// that are under or too close to the seabed, and spawns the group around that point.
//
// With Source = BakedPCGPoints it uses habitat-tagged seabed points baked from PCG instead, so each
// species only appears over the habitats it uses.
UCLASS()
class WATERBASIC_API AFishSpawner : public AActor
{
    GENERATED_BODY()

public:
    AFishSpawner();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UBoxComponent> Box;

    // Which actor to spawn. Set this to BP_Fish.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner")
    TSubclassOf<AFishBase> FishClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner", meta = (TitleProperty = "Species"))
    TArray<FFishSpawnEntry> SpeciesList;

    // Fixed: always MaxFish. PerArea: scales with the box's size.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner")
    EFishCountMode CountMode = EFishCountMode::PerArea;

    // PerArea: fish per 1000 square metres of box footprint (top-down area). 5 = one fish per ~200 m2.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner", meta = (ClampMin = "0.0", EditCondition = "CountMode == EFishCountMode::PerArea"))
    float FishPer1000SqM = 5.f;

    // PerArea: count only the part of the footprint that is water at least MinWaterDepth deep,
    // so a box half over land doesn't cram a full box's worth of fish into the wet half
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner", meta = (EditCondition = "CountMode == EFishCountMode::PerArea"))
    bool bCountWaterAreaOnly = true;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner", meta = (ClampMin = "0.0", Units = "cm", EditCondition = "CountMode == EFishCountMode::PerArea && bCountWaterAreaOnly"))
    float MinWaterDepth = 100.f;

    // Fixed: the number of fish. PerArea: a hard cap, so a huge box can't blow the VR frame budget.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner", meta = (ClampMin = "0"))
    int32 MaxFish = 30;

    // Editor readout, updated when you move or resize the box, e.g. "~24 fish (6400 m2, 75% water)"
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Spawner", Transient)
    FString TargetPreview;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner")
    bool bSpawnOnBeginPlay = true;

    // EX 18: every species in SpeciesList (with weight > 0) gets at least one group from this spawner,
    // before the weighted random fill, so a complete field guide is always possible.
    // The guaranteed groups count toward the target, so a small target can be all guarantees.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner")
    bool bGuaranteeEverySpecies = true;

    // PCG mode: if no baked point under this spawner has a habitat the species uses (coral fish over a
    // tile with no coral), place its guaranteed group anywhere valid in the box instead of skipping it
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner", meta = (EditCondition = "bGuaranteeEverySpecies"))
    bool bGuaranteeIgnoresHabitatIfNeeded = true;

    // Whether Spawn Weight is a share of fish (default) or a share of groups
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner")
    EFishWeightMode WeightMode = EFishWeightMode::PerFish;

    // ---- Proximity spawning ----
    // On: nothing spawns at the start. Fish are created in a ring around the diver as they swim, and removed
    // when left far behind, so there is always something new close by and no fish is photographed twice for lack of choice.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity")
    bool bProximitySpawning = true;

    // Fish to keep within ActivationRadius of the diver
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (ClampMin = "0", EditCondition = "bProximitySpawning"))
    int32 NearbyTarget = 18;

    // Never more fish than this alive from this spawner at once (VR frame budget)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (ClampMin = "1", EditCondition = "bProximitySpawning"))
    int32 MaxLiveFish = 40;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (Units = "cm", EditCondition = "bProximitySpawning"))
    float ActivationRadius = 4500.f;

    // New groups appear between these distances from the diver (past the usual water visibility, so they do not pop in)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (Units = "cm", EditCondition = "bProximitySpawning"))
    float SpawnRingMin = 2200.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (Units = "cm", EditCondition = "bProximitySpawning"))
    float SpawnRingMax = 4200.f;

    // Fish farther than this from the diver are removed
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (Units = "cm", EditCondition = "bProximitySpawning"))
    float DespawnDistance = 7500.f;

    // A listed species that has not been spawned for this long is favoured, so rare fish keep turning up
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Proximity", meta = (Units = "s", EditCondition = "bProximitySpawning"))
    float RareRespawnSeconds = 150.f;

    // Where spawn points come from
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner")
    EFishSpawnSource Source = EFishSpawnSource::Box;

    // ---- PCG ----

    // The actor whose PCG component produced the fish points (your PCG volume)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|PCG", meta = (EditCondition = "Source == EFishSpawnSource::BakedPCGPoints"))
    TObjectPtr<AActor> PCGSource = nullptr;

    // Output pin on that graph's Output node that carries the habitat-tagged points
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|PCG", meta = (EditCondition = "Source == EFishSpawnSource::BakedPCGPoints"))
    FName PCGOutputPin = TEXT("FishSpawns");

    // Keep only points inside this spawner's box (lets several spawners share one PCG graph)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|PCG", meta = (EditCondition = "Source == EFishSpawnSource::BakedPCGPoints"))
    bool bOnlyPointsInsideBox = true;

    // Saved with the level. Filled by "Bake Spawn Points From PCG"; nothing reads PCG at runtime.
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Spawner|PCG", AdvancedDisplay)
    TArray<FFishSpawnPoint> BakedPoints;

    // Summary of the last bake, e.g. "412 points: Coral=300 Turf=80 ..."
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Spawner|PCG")
    FString BakedSummary;

    // Editor button: copy the habitat-tagged points from PCGSource's generated output into BakedPoints.
    // Generate the PCG volume first. Bake again whenever the graph or terrain changes.
    UFUNCTION(CallInEditor, Category = "Spawner|PCG")
    void BakeSpawnPointsFromPCG();

    UFUNCTION(CallInEditor, Category = "Spawner|PCG")
    void ClearBakedPoints();

    // Tries to find a valid point for one group before giving up on it
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Advanced", meta = (ClampMin = "1"))
    int32 MaxAttemptsPerGroup = 25;

    // Actors the seabed check should not count as ground, e.g. a water-surface plane with collision
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Advanced")
    TArray<TObjectPtr<AActor>> SeabedTraceIgnore;

    // Surface height used when a point is not over any zone. World Z (cm).
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawner|Advanced")
    float FallbackSurfaceZ = 0.f;

    // How many fish this spawner aims to keep alive (MaxFish, or the area-based count capped at MaxFish)
    UFUNCTION(BlueprintPure, Category = "Spawner")
    int32 GetTargetFishCount() const;

    // Top-down area of the box in square metres
    UFUNCTION(BlueprintPure, Category = "Spawner")
    float GetFootprintAreaSqM() const;

    // 0-1: share of the footprint that is water at least MinWaterDepth deep (sampled on a grid)
    UFUNCTION(BlueprintCallable, Category = "Spawner")
    float EstimateWaterFraction() const;

    // Fills the box up to the target count. Returns how many fish were spawned by this call.
    UFUNCTION(BlueprintCallable, Category = "Spawner")
    int32 SpawnFish();

    // Destroys every fish this spawner made
    UFUNCTION(BlueprintCallable, Category = "Spawner")
    void ClearFish();

    UFUNCTION(BlueprintCallable, Category = "Spawner")
    void Respawn() { ClearFish(); SpawnFish(); }

    UFUNCTION(BlueprintPure, Category = "Spawner")
    int32 GetLiveFishCount() const;

protected:
    virtual void BeginPlay() override;
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    // Chance of picking this entry for the next GROUP. In PerFish mode it is divided by the
    // species' average group size. With bUseHabitat it is also multiplied by the habitat weight.
    float GetGroupPickWeight(const FFishSpawnEntry& Entry, bool bUseHabitat, EFishHabitat Habitat) const;

    // Weighted random pick from SpeciesList. Null if nothing has weight.
    UFishSpeciesData* PickSpecies() const;

    // Same, but each weight is also multiplied by the species' weight for this habitat
    UFishSpeciesData* PickSpeciesForHabitat(EFishHabitat Habitat) const;

    // Shared roll used by both picks
    UFishSpeciesData* PickWeighted(bool bUseHabitat, EFishHabitat Habitat) const;

    // "expected fish share: Manini 67%, Humuhumu 27%, ..." for the log (ignores habitat)
    FString DescribeExpectedShares() const;

    // A point in the water column above a baked seabed point that suits this species
    bool FindPointAbove(const UFishSpeciesData* Species, const FVector& SeabedPoint, FVector& OutPoint, FFishSpawnRejects& Rejects) const;

    // One group of every listed species that has no live fish from this spawner yet (bGuaranteeEverySpecies)
    void SpawnGuaranteedGroups(int32& Remaining, int32& Spawned, TMap<FString, int32>& PerSpecies, FFishSpawnRejects& Rejects);

    // The two spawn modes. Both add to Spawned / PerSpecies / Rejects.
    void SpawnFromBox(int32& Remaining, int32& Spawned, int32& FailedGroups, TMap<FString, int32>& PerSpecies, FFishSpawnRejects& Rejects);
    void SpawnFromBakedPoints(int32& Remaining, int32& Spawned, int32& FailedGroups, TMap<FString, int32>& PerSpecies, FFishSpawnRejects& Rejects);

    // Spawns one group around Center (trimmed to Remaining). Returns how many spawned.
    int32 SpawnGroup(UFishSpeciesData* Species, const FVector& Center, int32 Remaining, bool bRequireInBox, TMap<FString, int32>& PerSpecies);

    bool IsInsideBox(const FVector& Point, bool bIgnoreHeight) const;

    // A random point in the box that suits this species. False if none found.
    bool FindSpawnPoint(const UFishSpeciesData* Species, FVector& OutPoint, FFishSpawnRejects& Rejects) const;

    // Depth band + seabed clearance check for one exact point
    bool IsValidFishPoint(const UFishSpeciesData* Species, const FVector& Point, FFishSpawnRejects* Rejects = nullptr, bool bRequireInBox = true) const;

    float GetSurfaceZAt(const FVector& Point) const;

    AFishBase* SpawnOne(UFishSpeciesData* Species, const FVector& Location);

    TArray<TWeakObjectPtr<AFishBase>> SpawnedFish;

    // Proximity mode: one pass every ProximityInterval seconds
    void TickProximity();
    bool TrySpawnNearPlayer(const FVector& PlayerLoc, const FVector& PlayerFwd, int32& NearbyCount);
    float ProximityTimer = 0.f;
    float ProximityElapsed = 0.f;
    TMap<TWeakObjectPtr<const UFishSpeciesData>, float> LastSpawnTime;
};

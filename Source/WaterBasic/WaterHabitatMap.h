#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HabitatPoints.h"
#include "WaterHabitatMap.generated.h"

// What the seabed is like around a point: one share per habitat, plus how much of the
// sample circle is mapped at all (Coverage = sum of Shares; 0 over open, unmapped water)
struct FWaterHabitatMix
{
    float Shares[HabitatPoints::NumHabitats] = {};
    float Coverage = 0.f;

    EFishHabitat GetMain() const;
    FString ToString() const;      // "Coral 62% Sand 20% (cover 82%)"
};

// One per dive site. Press "Bake Habitat From PCG" in the editor: it reads the PCG volume's
// FishSpawns points (same pin and tags the fish spawners use) into a world-aligned 2D grid
// covering the whole site. Each cell holds the habitat mix in a SampleRadius circle around it
// (from the habitat settings), softened across a couple of cells so edges blend.
//
// Saved with the level. At runtime a lookup is one bilinear sample: no traces, no PCG, no
// landscape-layer reads (which aren't available outside the editor anyway).
// Memory: one byte per habitat per cell, ~130 KB for a 600 x 750 m site at 5 m cells.
//
// Swim.Debug 1 draws the cells around the diver coloured by their main habitat.
UCLASS(HideCategories = (Rendering, Physics, Collision, Input, HLOD, Replication, Networking, LOD, Cooking, Actor))
class WATERBASIC_API AWaterHabitatMap : public AActor
{
    GENERATED_BODY()

public:
    AWaterHabitatMap();

    // The actor whose PCG component produced the fish points (your PCG volume)
    UPROPERTY(EditAnywhere, Category = "Habitat Map|PCG")
    TObjectPtr<AActor> PCGSource = nullptr;

    // Output pin on the graph's Output node that carries the habitat-tagged points
    UPROPERTY(EditAnywhere, Category = "Habitat Map|PCG")
    FName PCGOutputPin = TEXT("FishSpawns");

    // Grid cell size
    UPROPERTY(EditAnywhere, Category = "Habitat Map", meta = (ClampMin = "1.0", ClampMax = "50.0", Units = "m"))
    float CellSize = 5.f;

    // Width of the soft edge of the sample circle, in cells, so habitat boundaries blend
    UPROPERTY(EditAnywhere, Category = "Habitat Map", meta = (ClampMin = "0.0", ClampMax = "6.0"))
    float EdgeSoftenCells = 2.f;

    // PCG points are scattered, not wall-to-wall. A sample circle whose cells are at least this
    // share occupied by points counts as fully mapped seabed. Lower it if a fully reefed area
    // still reads as partly open water in Water.Status.
    UPROPERTY(EditAnywhere, Category = "Habitat Map", meta = (ClampMin = "0.01", ClampMax = "1.0"))
    float FullCoverageFraction = 0.25f;

    // Swim.Debug drawing: how far around the diver to draw cells
    UPROPERTY(EditAnywhere, Category = "Habitat Map|Debug", meta = (ClampMin = "5.0", Units = "m"))
    float DebugDrawRadius = 25.f;

    // Summary of the last bake
    UPROPERTY(VisibleInstanceOnly, Category = "Habitat Map|Baked")
    FString BakedSummary = TEXT("not baked");

    // Editor button: read the PCG volume's habitat points into the grid. Generate the PCG volume
    // first; bake again whenever the graph, terrain or habitat Sample Radius changes.
    UFUNCTION(CallInEditor, Category = "Habitat Map")
    void BakeHabitatFromPCG();

    UFUNCTION(CallInEditor, Category = "Habitat Map")
    void ClearHabitat();

    bool HasData() const { return NumX > 0 && NumY > 0 && Cells.Num() == NumX * NumY * HabitatPoints::NumHabitats; }

    // One bilinear sample of the grid. Outside the grid (or unmapped water) gives Coverage 0.
    FWaterHabitatMix SampleMix(const FVector& WorldPosition) const;

    static FColor GetHabitatDebugColor(EFishHabitat Habitat);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    // ---- Baked grid (saved with the level) ----

    // World XY (cm) of the grid's min corner
    UPROPERTY()
    FVector2D GridOrigin = FVector2D::ZeroVector;

    UPROPERTY()
    float GridCellCm = 500.f;

    UPROPERTY()
    int32 NumX = 0;

    UPROPERTY()
    int32 NumY = 0;

    // NumX * NumY * NumHabitats bytes, row-major (Y rows of X cells). Byte = share * 255,
    // already scaled by coverage, so a cell's bytes sum to at most 255.
    UPROPERTY()
    TArray<uint8> Cells;

    // Adds cell (X, Y)'s shares * Weight into Out (cells outside the grid add nothing)
    void Accumulate(int32 X, int32 Y, float Weight, FWaterHabitatMix& Out) const;

    void DrawDebugCells() const;
};

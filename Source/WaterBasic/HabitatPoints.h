#pragma once

#include "CoreMinimal.h"
#include "FishSpeciesData.h"          // EFishHabitat
#include "HabitatPoints.generated.h"

// One seabed point baked from PCG (moved here from FishSpawner.h so the fish spawners and the
// water habitat map share one definition and one reader)
USTRUCT(BlueprintType)
struct FFishSpawnPoint
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Spawn")
    FVector Location = FVector::ZeroVector;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Spawn")
    EFishHabitat Habitat = EFishHabitat::Unknown;
};

// What one read of a PCG volume's habitat-tagged output produced
struct FHabitatPointRead
{
    TArray<FFishSpawnPoint> Points;
    int32 DataCount = 0;     // pieces of point data found on the pin
    int32 Untagged = 0;      // points whose data had no tag matching an EFishHabitat name
    FString Error;           // set when the read could not start (no source, no PCG component)
};

// The ONE place that knows how the PCG reef graph hands over habitat points.
// Each habitat branch reaches the output pin as its own piece of data carrying its tag
// (e.g. "Coral"). Don't Merge the branches in the graph, or the tags are lost.
namespace HabitatPoints
{
#if WITH_EDITOR
    // Reads every habitat-tagged point on OutputPin of PCGSource's generated output (no filtering).
    // Editor only: nothing reads PCG at runtime. Returns false (and sets Out.Error) if it couldn't start.
    WATERBASIC_API bool ReadFromPCG(const AActor* PCGSource, FName OutputPin, FHabitatPointRead& Out);
#endif

    // "Coral", "Mud", ... (the enum's name)
    WATERBASIC_API FString HabitatName(EFishHabitat Habitat);

    // Number of EFishHabitat values (Coral .. Unknown)
    constexpr int32 NumHabitats = static_cast<int32>(EFishHabitat::Unknown) + 1;
}

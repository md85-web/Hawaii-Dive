#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FishSpeciesData.h"          // EFishHabitat
#include "WaterHabitatSettings.generated.h"

// How one seabed habitat changes the water above it
USTRUCT(BlueprintType)
struct FWaterHabitatFog
{
    GENERATED_BODY()

    // Multiplies the zone's visibility. 0.4 = mud cuts visibility to 40%.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat", meta = (ClampMin = "0.05", ClampMax = "2.0"))
    float VisibilityMultiplier = 1.f;

    // Hue the water shifts toward over this habitat. Brightness stays the zone's, so deep water
    // over mud is still dark, just browner.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat")
    FLinearColor Tint = FLinearColor::White;

    // 0 = no tint. 1 = the full tint when the diver is surrounded by only this habitat;
    // it blends in at the habitat's share of the mix.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float TintStrength = 0.f;
};

// Per-habitat water look. Make one asset (Miscellaneous > Data Asset > WaterHabitatSettings),
// put it in /Game/Levels/WaterData and point Project Settings > Game > Water Atmosphere at it.
// With no asset assigned, these class defaults are used (the plan's starting values).
UCLASS(BlueprintType)
class WATERBASIC_API UWaterHabitatSettings : public UDataAsset
{
    GENERATED_BODY()

public:
    UWaterHabitatSettings();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat", meta = (ForceInlineRow))
    TMap<EFishHabitat, FWaterHabitatFog> Habitats;

    // The habitat mix is averaged over a circle this big around the diver. Baked into the
    // habitat map, so re-bake after changing it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Habitat", meta = (ClampMin = "1.0", Units = "m"))
    float SampleRadius = 20.f;

    // Safe lookup: a habitat missing from the map counts as "no effect"
    const FWaterHabitatFog& Get(EFishHabitat Habitat) const;
};

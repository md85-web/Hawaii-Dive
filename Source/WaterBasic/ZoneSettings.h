#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ZoneSettings.generated.h"

class UMaterialInterface;

UCLASS(BlueprintType)
class WATERBASIC_API UZoneSettings : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
    FName ZoneName = TEXT("Zone");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
    FLinearColor DebugColor = FLinearColor(0.f, 0.8f, 1.f);

    // 0 = no drag. Higher = more resistance.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone", meta = (ClampMin = "0.0"))
    float DragCoefficient = 0.f;

    // ---- Water fog (read by UWaterAtmosphereSubsystem) ----
    // The zone gives the baseline look, blended from Shallow to Deep as the diver's head goes from
    // the surface down to DeepAtDepth. The seabed habitat then scales visibility and tints it.
    // Defaults are the plan's "Default bay water" starting values, so existing zone assets
    // (DA_Calm) keep working untouched.

    // Fog colour just under the surface
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water Fog")
    FLinearColor ShallowFogColor = FLinearColor(FColor(0x4C, 0x9A, 0x8E));   // #4C9A8E green-blue

    // Fog colour at DeepAtDepth and below
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water Fog")
    FLinearColor DeepFogColor = FLinearColor(FColor(0x16, 0x40, 0x5A));      // #16405A

    // Distance at which things vanish into the fog, just under the surface
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water Fog", meta = (ClampMin = "0.5", Units = "m"))
    float ShallowVisibility = 12.f;

    // Same, at DeepAtDepth and below
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water Fog", meta = (ClampMin = "0.5", Units = "m"))
    float DeepVisibility = 8.f;

    // Head depth below the surface where the Deep values are fully reached
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water Fog", meta = (ClampMin = "0.1", Units = "m"))
    float DeepAtDepth = 10.f;

    // ---- Water surface (drawn by AZoneActor on the top face of its box) ----

    // Material for the visible water surface. Two-sided, translucent, "Compute Fog Per Pixel" on.
    // Empty = no visible surface (the zone still works).
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water Surface")
    TObjectPtr<UMaterialInterface> SurfaceMaterial = nullptr;
};

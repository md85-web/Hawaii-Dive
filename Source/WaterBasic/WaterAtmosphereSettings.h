#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "WaterAtmosphereSettings.generated.h"

class UMaterialParameterCollection;
class UMaterialInterface;
class UWaterHabitatSettings;

// Project Settings > Game > Water Atmosphere.
// Everything UWaterAtmosphereSubsystem needs, so no level needs a placed actor for the water look.
//
// QUEST / ANDROID COOKING: these are soft references, so assets reached only from here are NOT
// cooked automatically. DefaultGame.ini lists /Game/Materials and /Game/Levels/WaterData under
// "Additional Asset Directories to Cook"; keep the habitat settings asset in /Game/Levels/WaterData.
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Water Atmosphere"))
class WATERBASIC_API UWaterAtmosphereSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UWaterAtmosphereSettings();

    virtual FName GetCategoryName() const override { return TEXT("Game"); }

    // The habitat settings asset if one is assigned (loaded on first use), else the class defaults.
    // Never null.
    static const UWaterHabitatSettings* GetHabitatSettings();

    // ---- Assets ----

    // Holds UnderwaterBlend, SurfaceZ, WaterFogColor, WaterVisibility (and the comfort VignetteStrength)
    UPROPERTY(Config, EditAnywhere, Category = "Assets")
    TSoftObjectPtr<UMaterialParameterCollection> Collection;

    // Post-process material added to the whole level (the vignette). Empty = none.
    UPROPERTY(Config, EditAnywhere, Category = "Assets")
    TSoftObjectPtr<UMaterialInterface> PostProcessMaterial;

    // Per-habitat visibility and tint. Empty = the class defaults (the plan's starting values).
    UPROPERTY(Config, EditAnywhere, Category = "Assets")
    TSoftObjectPtr<UWaterHabitatSettings> HabitatSettings;

    // ---- MPC parameter names ----

    UPROPERTY(Config, EditAnywhere, Category = "MPC")
    FName BlendParamName = TEXT("UnderwaterBlend");

    UPROPERTY(Config, EditAnywhere, Category = "MPC")
    FName SurfaceParamName = TEXT("SurfaceZ");

    UPROPERTY(Config, EditAnywhere, Category = "MPC")
    FName FogColorParamName = TEXT("WaterFogColor");

    UPROPERTY(Config, EditAnywhere, Category = "MPC")
    FName VisibilityParamName = TEXT("WaterVisibility");

    // ---- Timing ----

    // How often the target look is worked out (zone, depth, habitat). The fog eases every frame.
    UPROPERTY(Config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0.02", Units = "s"))
    float UpdateInterval = 0.1f;

    // Time for colour and visibility to get ~95% of the way to a new target
    UPROPERTY(Config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0.01", Units = "s"))
    float ColorEaseTime = 1.5f;

    // Same, for going in and out of the water
    UPROPERTY(Config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0.01", Units = "s"))
    float SurfaceEaseTime = 0.15f;

    // The head counts as under once it is this far below the surface, and as out once it is this far
    // above it. In between it keeps its last state, so a VR head bobbing at the waterline doesn't
    // flip the fog on and off every update.
    UPROPERTY(Config, EditAnywhere, Category = "Timing", meta = (ClampMin = "0.0", ClampMax = "50.0", Units = "cm"))
    float SurfaceHysteresis = 5.f;

    // ---- Fog ----

    // Visibility (m) -> height-fog density. Calibrate once: put markers at 5, 10 and 20 m,
    // run Water.Override 10, and adjust until the 10 m marker just disappears.
    // 56.4 = fog reaches 98% at the visibility distance. Unreal's height fog fades as
    // exp2(-Density / 1000 * distance in cm), so Density = log2(50) * 10 / metres = 56.4 / metres.
    UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0.01"))
    float VisibilityToDensity = 56.4f;

    // Height-fog falloff underwater. Low = the water thickens gently toward the seabed.
    // Density is corrected at the head, so visibility where the diver is always matches the target.
    UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "2.0"))
    float WaterFogHeightFalloff = 0.2f;

    // Multiplies the fog colour before it goes to the fog's inscattering luminance.
    // Raise it if murky water looks too dark on the headset, lower it if it glows.
    UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0.0"))
    float FogLuminanceScale = 1.f;

    // Push to the fog only when density or colour moved more than this fraction (0.005 = 0.5%).
    // Each push marks the fog's render state dirty; a still diver causes no pushes at all.
    UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0.0", ClampMax = "0.1"))
    float PushThreshold = 0.005f;

    // Warn at play start when the level's own height fog (used for AIR, above the water) is denser
    // than this. A dense air fog looks the same above and below the water.
    UPROPERTY(Config, EditAnywhere, Category = "Fog", meta = (ClampMin = "0.0"))
    float DenseAirFogWarning = 0.05f;

    // Spawn an Exponential Height Fog if the level has none
    UPROPERTY(Config, EditAnywhere, Category = "Fog")
    bool bSpawnFogIfMissing = true;

    // Used for air when the level has no fog of its own (only when one is spawned)
    UPROPERTY(Config, EditAnywhere, Category = "Fog|Air Defaults", meta = (ClampMin = "0.0"))
    float AirFogDensity = 0.f;

    UPROPERTY(Config, EditAnywhere, Category = "Fog|Air Defaults")
    FLinearColor AirFogColor = FLinearColor(0.45f, 0.6f, 0.75f);

    UPROPERTY(Config, EditAnywhere, Category = "Fog|Air Defaults", meta = (ClampMin = "0.0"))
    float AirFogHeightFalloff = 0.2f;
};

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WaterHabitatMap.h"           // FWaterHabitatMix
#include "WaterAtmosphereSubsystem.generated.h"

class AWaterHabitatMap;
class UExponentialHeightFogComponent;
class UMaterialParameterCollection;
class UMaterialParameterCollectionInstance;
class UWaterHabitatSettings;
class APostProcessVolume;

// Sets the level's water look from three inputs: the zone the diver's head is in, how deep the
// head is, and the habitat on the seabed around them (from the baked AWaterHabitatMap).
//
//   every 0.1 s  work out a target colour + visibility (zone baseline by depth, then habitat)
//   every frame  ease toward it (frame-rate independent), then
//                - Exponential Height Fog: written only when it moved > ~0.5% (each write marks
//                  render state dirty; a still diver causes none)
//                - MPC_Underwater: UnderwaterBlend, SurfaceZ, WaterFogColor, WaterVisibility,
//                  written only when they change
//   above water  everything blends back to the level's own air fog through UnderwaterBlend
//
// Built for Meta Quest 3: engine height fog only (part of the mobile base pass, no extra GPU pass,
// works with Mobile HDR on or off), volumetric fog forced off, no traces or actor searches per
// frame, lights untouched. Replaces AUnderwaterSensor: nothing needs placing in a level.
//
// Console: Water.Status            prints zone, depth, habitat mix, current fog and push counts
//          Water.Override <metres> forces visibility (for calibration); 0 = off
UCLASS()
class WATERBASIC_API UWaterAtmosphereSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    // Dev menu: switch the water fog off (both the height fog and the cave materials' fog)
    // Rough water type: darker, thicker water, big swell on the surface and a current that pushes the diver about
    // bRoughWater forces the roughest sea (Settings / dev menu); otherwise the level's own sea state is used
    static inline bool bRoughWater = false;

    // 0 calm .. 1 storm: worked out per level from how far the open water reaches from shore (ComputeSeaState)
    static inline float SeaState = 0.f;

    static inline bool bDevNoFog = false;

    // Game and PIE worlds only
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    void RegisterHabitatMap(AWaterHabitatMap* Map);
    void UnregisterHabitatMap(AWaterHabitatMap* Map);

    // The MPC every water/comfort system writes to (from Project Settings > Water Atmosphere)
    UMaterialParameterCollection* GetCollection() const { return MPC; }

    // 0 = head in air, 1 = head underwater (eased)
    float GetUnderwaterBlend() const { return CurBlend; }

    // Current eased underwater visibility in metres
    float GetVisibility() const { return CurVisibility; }

    // Forces visibility (metres) for calibration; <= 0 turns the override off
    void SetVisibilityOverride(float Metres);

    // Multi-line status for Water.Status
    FString DescribeStatus() const;

private:
    // Everything this system writes to the height fog
    struct FFogValues
    {
        float Density = 0.f;
        float HeightFalloff = 0.2f;
        float SecondDensity = 0.f;
        float MaxOpacity = 1.f;
        float StartDistance = 0.f;
        FLinearColor Inscattering = FLinearColor::Black;
        FLinearColor Directional = FLinearColor::Black;
        FLinearColor SkyContribution = FLinearColor::White;

        static FFogValues Lerp(const FFogValues& A, const FFogValues& B, float Alpha);
        bool DiffersFrom(const FFogValues& Other, float Threshold) const;
    };

    void FindLevelObjects();             // once at begin play: fog, habitat map, MPC, post-process
    void UpdateTarget();                 // 10 Hz
    void Ease(float DeltaTime);          // every frame
    void ApplyToFog(float HeadZ);
    void ApplyToMPC();
    void ApplySurfaceType();
    void ComputeSeaState();       // once per level: open-water fetch -> expected wave intensity
    void ShowDebug() const;

    bool GetHeadLocation(FVector& Out) const;

    FFogValues ReadFog(const UExponentialHeightFogComponent& Component) const;
    void WriteFog(UExponentialHeightFogComponent& Component, const FFogValues& Values);

    // ---- Things found once ----
    TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
    TWeakObjectPtr<AWaterHabitatMap> HabitatMap;
    TWeakObjectPtr<UMaterialParameterCollectionInstance> MPCInstance;
    TWeakObjectPtr<APostProcessVolume> PostProcess;

    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> MPC;

    // Keeps a loaded habitat settings asset alive (null when using the class defaults)
    UPROPERTY()
    TObjectPtr<UObject> HabitatSettingsKeepAlive;

    const UWaterHabitatSettings* HabitatSettings = nullptr;

    FFogValues AirFog;
    bool bStarted = false;
    int32 AppliedSurfaceLevel = -1;     // 0 calm, 1 choppy, 2 storm
    float AutoSeaState = 0.f;
    bool bHaveTarget = false;
    float TimeToNextUpdate = 0.f;

    // ---- Target (10 Hz) ----
    FLinearColor TargetColor = FLinearColor::Black;
    float TargetVisibility = 10.f;
    float TargetBlend = 0.f;

    // ---- Current (eased every frame) ----
    FLinearColor CurColor = FLinearColor::Black;
    float CurVisibility = 10.f;
    float CurBlend = 0.f;
    float SurfaceZ = 0.f;

    float VisibilityOverride = 0.f;

    // ---- Last values written (so unchanged values are never re-sent) ----
    FFogValues LastFog;
    bool bFogWritten = false;
    float LastMPCBlend = -1.f;
    float LastMPCSurfaceZ = TNumericLimits<float>::Max();
    float LastMPCVisibility = -1.f;
    FLinearColor LastMPCColor = FLinearColor(-1.f, -1.f, -1.f, -1.f);
    bool bWarnedMissingParams = false;

    // ---- For Water.Status / Swim.Debug ----
    FName ZoneName = NAME_None;
    float HeadDepthM = 0.f;
    FVector LastHead = FVector::ZeroVector;
    int32 SurfaceCrossings = 0;
    float ZoneVisibility = 0.f;
    FWaterHabitatMix Mix;
    int32 FogWrites = 0;
    int32 MPCWrites = 0;
    double StartTime = 0.0;
};

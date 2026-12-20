#include "WaterAtmosphereSubsystem.h"
#include "SwimSettings.h"
#include "WaterAtmosphereSettings.h"
#include "WaterHabitatSettings.h"
#include "WaterHabitatMap.h"
#include "ZoneActor.h"
#include "ZoneSettings.h"
#include "ZoneSubsystem.h"
#include "SwimDebug.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

DEFINE_LOG_CATEGORY_STATIC(LogWaterAtmosphere, Log, All);

namespace
{
    // Frame-rate independent ease: covers ~95% of the gap in EaseTime seconds
    float EaseAlpha(float DeltaTime, float EaseTime)
    {
        return 1.f - FMath::Exp(-3.f * DeltaTime / FMath::Max(EaseTime, KINDA_SMALL_NUMBER));
    }

    bool ColorDiffers(const FLinearColor& A, const FLinearColor& B, float Threshold)
    {
        // Relative to the brighter of the two, with a floor so near-black doesn't flicker
        const float Scale = FMath::Max3(A.GetMax(), B.GetMax(), 0.05f);
        return FMath::Abs(A.R - B.R) > Threshold * Scale
            || FMath::Abs(A.G - B.G) > Threshold * Scale
            || FMath::Abs(A.B - B.B) > Threshold * Scale;
    }

    bool ScalarDiffers(float A, float B, float Threshold, float Floor)
    {
        return FMath::Abs(A - B) > Threshold * FMath::Max3(FMath::Abs(A), FMath::Abs(B), Floor);
    }
}

// ---- FFogValues ----

UWaterAtmosphereSubsystem::FFogValues UWaterAtmosphereSubsystem::FFogValues::Lerp(const FFogValues& A, const FFogValues& B, float Alpha)
{
    FFogValues Out;
    Out.Density         = FMath::Lerp(A.Density, B.Density, Alpha);
    Out.HeightFalloff   = FMath::Lerp(A.HeightFalloff, B.HeightFalloff, Alpha);
    Out.SecondDensity   = FMath::Lerp(A.SecondDensity, B.SecondDensity, Alpha);
    Out.MaxOpacity      = FMath::Lerp(A.MaxOpacity, B.MaxOpacity, Alpha);
    Out.StartDistance   = FMath::Lerp(A.StartDistance, B.StartDistance, Alpha);
    Out.Inscattering    = FMath::Lerp(A.Inscattering, B.Inscattering, Alpha);
    Out.Directional     = FMath::Lerp(A.Directional, B.Directional, Alpha);
    Out.SkyContribution = FMath::Lerp(A.SkyContribution, B.SkyContribution, Alpha);
    return Out;
}

bool UWaterAtmosphereSubsystem::FFogValues::DiffersFrom(const FFogValues& O, float T) const
{
    return ScalarDiffers(Density, O.Density, T, 1e-4f)
        || ScalarDiffers(HeightFalloff, O.HeightFalloff, T, 1e-3f)
        || ScalarDiffers(SecondDensity, O.SecondDensity, T, 1e-4f)
        || ScalarDiffers(MaxOpacity, O.MaxOpacity, T, 0.01f)
        || ScalarDiffers(StartDistance, O.StartDistance, T, 10.f)
        || ColorDiffers(Inscattering, O.Inscattering, T)
        || ColorDiffers(Directional, O.Directional, T)
        || ColorDiffers(SkyContribution, O.SkyContribution, T);
}

// ---- Lifetime ----

bool UWaterAtmosphereSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UWaterAtmosphereSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    // The zone subsystem answers "which zone, how deep"; make sure it exists first
    Collection.InitializeDependency<UZoneSubsystem>();
    Super::Initialize(Collection);
}

void UWaterAtmosphereSubsystem::Deinitialize()
{
    bStarted = false;
    Fog.Reset();
    HabitatMap.Reset();
    MPCInstance.Reset();
    PostProcess.Reset();
    Super::Deinitialize();
}

TStatId UWaterAtmosphereSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UWaterAtmosphereSubsystem, STATGROUP_Tickables);
}

void UWaterAtmosphereSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    bRoughWater = USwimSettings::Get()->bRoughWater;      // forced rough water (test option)
    FindLevelObjects();
    ComputeSeaState();
    bStarted = true;
    bHaveTarget = false;
    TimeToNextUpdate = 0.f;
    StartTime = InWorld.GetTimeSeconds();
}

void UWaterAtmosphereSubsystem::FindLevelObjects()
{
    UWorld* World = GetWorld();
    if (!World) return;

    const UWaterAtmosphereSettings* Settings = GetDefault<UWaterAtmosphereSettings>();

    // Habitat settings (asset or class defaults)
    HabitatSettings = UWaterAtmosphereSettings::GetHabitatSettings();
    HabitatSettingsKeepAlive = (HabitatSettings != GetDefault<UWaterHabitatSettings>())
        ? const_cast<UWaterHabitatSettings*>(HabitatSettings) : nullptr;

    // MPC
    MPC = Settings->Collection.LoadSynchronous();
    MPCInstance = MPC ? World->GetParameterCollectionInstance(MPC) : nullptr;
    if (!MPC)
    {
        UE_LOG(LogWaterAtmosphere, Warning, TEXT("No MPC: set Project Settings > Game > Water Atmosphere > Collection. ")
                                            TEXT("Underwater materials and the comfort vignette won't update."));
    }

    // The level's height fog, or a new one
    for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
    {
        Fog = It->GetComponent();
        if (Fog.IsValid()) break;
    }

    if (Fog.IsValid())
    {
        AirFog = ReadFog(*Fog);
        UE_LOG(LogWaterAtmosphere, Log, TEXT("Using the level's height fog %s (air density %.4f, falloff %.3f, at Z %.0f)"),
               *GetNameSafe(Fog->GetOwner()), AirFog.Density, AirFog.HeightFalloff, Fog->GetComponentLocation().Z);
        if (AirFog.Density > Settings->DenseAirFogWarning)
        {
            const FString Msg = FString::Printf(
                TEXT("The level's Exponential Height Fog (%s) has density %.3f. That is the ABOVE-water fog, so the air ")
                TEXT("looks as foggy as the water. Lower its Fog Density (0.002-0.02 is light haze); the water look comes ")
                TEXT("from the zone's settings asset."), *GetNameSafe(Fog->GetOwner()), AirFog.Density);
            UE_LOG(LogWaterAtmosphere, Warning, TEXT("%s"), *Msg);
#if !UE_BUILD_SHIPPING
            if (GEngine) GEngine->AddOnScreenDebugMessage(INDEX_NONE, 12.f, FColor::Orange, Msg);
#endif
        }
    }
    else if (Settings->bSpawnFogIfMissing)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (AExponentialHeightFog* Spawned = World->SpawnActor<AExponentialHeightFog>(FVector::ZeroVector, FRotator::ZeroRotator, Params))
        {
            Fog = Spawned->GetComponent();
        }

        AirFog = FFogValues();
        AirFog.Density = Settings->AirFogDensity;
        AirFog.HeightFalloff = Settings->AirFogHeightFalloff;
        AirFog.Inscattering = Settings->AirFogColor;
        AirFog.SkyContribution = FLinearColor::White;
        UE_LOG(LogWaterAtmosphere, Log, TEXT("Level has no height fog; spawned one"));
    }
    else
    {
        UE_LOG(LogWaterAtmosphere, Warning, TEXT("Level has no Exponential Height Fog and spawning is off: no underwater fog."));
    }

    if (UExponentialHeightFogComponent* F = Fog.Get())
    {
        // Quest: volumetric fog is a compute pass the mobile renderer doesn't want
        F->SetVolumetricFog(false);
        bFogWritten = false;
    }

    // Habitat map (it also registers itself in BeginPlay)
    if (!HabitatMap.IsValid())
    {
        TActorIterator<AWaterHabitatMap> It(World);
        if (It)
        {
            HabitatMap = *It;     // first one; extras are reported when they register
        }
    }

    // Post-process material (the vignette), whole level, no volume needed
    if (UMaterialInterface* PPMaterial = Settings->PostProcessMaterial.LoadSynchronous())
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator, Params))
        {
            Volume->bUnbound = true;
            Volume->BlendWeight = 1.f;                    // the material's own Lerp does the fading
            Volume->Settings.AddBlendable(PPMaterial, 1.f);
            PostProcess = Volume;
        }
    }

    // Start dry: materials see "in air" until the first update says otherwise
    CurBlend = 0.f;
    LastMPCBlend = -1.f;
    ApplyToMPC();
}

void UWaterAtmosphereSubsystem::RegisterHabitatMap(AWaterHabitatMap* Map)
{
    if (!Map) return;
    if (HabitatMap.IsValid() && HabitatMap.Get() != Map)
    {
        UE_LOG(LogWaterAtmosphere, Warning, TEXT("More than one water habitat map in the level; using %s, ignoring %s"),
               *HabitatMap->GetName(), *Map->GetName());
        return;
    }
    HabitatMap = Map;
}

void UWaterAtmosphereSubsystem::UnregisterHabitatMap(AWaterHabitatMap* Map)
{
    if (HabitatMap.Get() == Map)
    {
        HabitatMap.Reset();
    }
}

void UWaterAtmosphereSubsystem::SetVisibilityOverride(float Metres)
{
    VisibilityOverride = FMath::Max(Metres, 0.f);
    TimeToNextUpdate = 0.f;          // apply on the next tick
}

// ---- Per frame ----

bool UWaterAtmosphereSubsystem::GetHeadLocation(FVector& Out) const
{
    const UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->PlayerCameraManager) return false;
    Out = PC->PlayerCameraManager->GetCameraLocation();
    return true;
}

void UWaterAtmosphereSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (!bStarted) return;

    SeaState = bRoughWater ? 1.f : AutoSeaState;
    if (AppliedSurfaceLevel != (SeaState > 0.7f ? 2 : SeaState > 0.3f ? 1 : 0)) ApplySurfaceType();

    TimeToNextUpdate -= DeltaTime;
    if (TimeToNextUpdate <= 0.f)
    {
        TimeToNextUpdate = GetDefault<UWaterAtmosphereSettings>()->UpdateInterval;
        UpdateTarget();
    }
    if (!bHaveTarget) return;

    Ease(DeltaTime);

    FVector Head;
    if (GetHeadLocation(Head))
    {
        ApplyToFog(Head.Z);
    }
    ApplyToMPC();

#if !UE_BUILD_SHIPPING
    if (SwimDebug::IsEnabled())
    {
        ShowDebug();
    }
#endif
}

void UWaterAtmosphereSubsystem::UpdateTarget()
{
    FVector Head;
    if (!GetHeadLocation(Head)) return;
    LastHead = Head;
    const UWaterAtmosphereSettings* Settings = GetDefault<UWaterAtmosphereSettings>();
    const float PrevTargetBlend = TargetBlend;

    // 1) Zone baseline, blended shallow -> deep by head depth
    const UZoneSubsystem* Zones = GetWorld()->GetSubsystem<UZoneSubsystem>();
    FWaterSample Water;
    if (Zones && Zones->QueryWater(Head, Water))
    {
        const UZoneSettings* Zone = Water.Zone->Settings ? Water.Zone->Settings.Get() : GetDefault<UZoneSettings>();

        SurfaceZ = Water.SurfaceZ;
        HeadDepthM = Water.DepthCm / 100.f;
        ZoneName = Water.Zone->GetZoneName();
        // Under / out with a small dead band around the surface (see SurfaceHysteresis)
        if (Water.DepthCm > Settings->SurfaceHysteresis)        TargetBlend = 1.f;
        else if (Water.DepthCm < -Settings->SurfaceHysteresis)  TargetBlend = 0.f;

        const float DepthAlpha = FMath::Clamp(FMath::Max(HeadDepthM, 0.f) / FMath::Max(Zone->DeepAtDepth, 0.1f), 0.f, 1.f);
        TargetColor = FMath::Lerp(Zone->ShallowFogColor, Zone->DeepFogColor, DepthAlpha);
        ZoneVisibility = FMath::Lerp(Zone->ShallowVisibility, Zone->DeepVisibility, DepthAlpha);
    }
    else
    {
        // Not over any zone: dry. Keep the last colour/visibility so leaving a zone doesn't pop.
        ZoneName = NAME_None;
        HeadDepthM = 0.f;
        TargetBlend = 0.f;
        if (!bHaveTarget)
        {
            const UZoneSettings* Defaults = GetDefault<UZoneSettings>();
            TargetColor = Defaults->ShallowFogColor;
            ZoneVisibility = Defaults->ShallowVisibility;
        }
    }

    // 2) Habitat: scales visibility, shifts the hue (unmapped water = zone baseline unchanged)
    float Visibility = ZoneVisibility;
    Mix = HabitatMap.IsValid() ? HabitatMap->SampleMix(Head) : FWaterHabitatMix();
    if (Mix.Coverage > 0.f && HabitatSettings)
    {
        float VisibilityMul = 1.f - Mix.Coverage;   // the unmapped share keeps the baseline
        FLinearColor TintSum = FLinearColor::Black;
        float TintWeight = 0.f;

        for (int32 i = 0; i < HabitatPoints::NumHabitats; ++i)
        {
            const float Share = Mix.Shares[i];
            if (Share <= 0.f) continue;
            const FWaterHabitatFog& H = HabitatSettings->Get(static_cast<EFishHabitat>(i));
            VisibilityMul += Share * H.VisibilityMultiplier;
            const float W = Share * H.TintStrength;
            TintSum += H.Tint * W;
            TintWeight += W;
        }
        Visibility *= VisibilityMul;

        if (TintWeight > KINDA_SMALL_NUMBER)
        {
            // Shift hue toward the tint but keep the zone's brightness, so deep stays dark
            const FLinearColor Tint = TintSum * (1.f / TintWeight);
            const float Scale = TargetColor.GetLuminance() / FMath::Max(Tint.GetLuminance(), 1e-4f);
            TargetColor = FMath::Lerp(TargetColor, Tint * Scale, FMath::Clamp(TintWeight, 0.f, 1.f));
        }
    }

    // Cave dive: the water turns black and closes in as you leave the daylight
    const FString Map = GetWorld()->GetMapName();
    if (Map.Contains(TEXT("Cave")) && !Map.Contains(TEXT("Hub")))
    {
        const float Dark = FMath::Clamp((HeadDepthM - 6.f) / 34.f, 0.f, 1.f);
        TargetColor = FMath::Lerp(TargetColor, FLinearColor(0.0012f, 0.004f, 0.007f), Dark);
        Visibility = FMath::Lerp(Visibility, FMath::Min(Visibility, 22.f), Dark);
    }

    if (SeaState > 0.01f)
    {
        Visibility *= FMath::Lerp(1.f, 0.45f, SeaState);
        TargetColor = TargetColor * FMath::Lerp(1.f, 0.5f, SeaState);
    }

    TargetVisibility = VisibilityOverride > 0.f ? VisibilityOverride : FMath::Max(Visibility, 0.5f);

    if (TargetBlend != PrevTargetBlend)
    {
        ++SurfaceCrossings;
        UE_LOG(LogWaterAtmosphere, Log, TEXT("Head %s the water: depth %.2f m, zone %s, head %s"),
               TargetBlend > 0.5f ? TEXT("went under") : TEXT("came out of"), HeadDepthM,
               ZoneName.IsNone() ? TEXT("none") : *ZoneName.ToString(), *Head.ToCompactString());
    }

    if (!bHaveTarget)
    {
        // First answer: snap, so play never starts with a fade from the defaults
        CurColor = TargetColor;
        CurVisibility = TargetVisibility;
        CurBlend = TargetBlend;
        bHaveTarget = true;
    }
}

void UWaterAtmosphereSubsystem::Ease(float DeltaTime)
{
    const UWaterAtmosphereSettings* Settings = GetDefault<UWaterAtmosphereSettings>();
    const float A = EaseAlpha(DeltaTime, Settings->ColorEaseTime);
    CurColor = FMath::Lerp(CurColor, TargetColor, A);
    CurVisibility = FMath::Lerp(CurVisibility, TargetVisibility, A);

    CurBlend = FMath::Lerp(CurBlend, TargetBlend, EaseAlpha(DeltaTime, Settings->SurfaceEaseTime));
    if (FMath::Abs(CurBlend - TargetBlend) < 0.001f)
    {
        CurBlend = TargetBlend;      // settle exactly, so a still diver stops writing
    }
}

// How rough this level's sea should be. Looks along the surface in 24 directions from the middle of the water:
// the further the open water runs before it meets land (the "fetch"), the bigger the waves can build. Sheltered
// bays, lagoons and the cave mouth (a few metres off the beach) stay calm; far-offshore sites get rough water.
void UWaterAtmosphereSubsystem::ComputeSeaState()
{
    AutoSeaState = 0.f;
    UWorld* World = GetWorld();
    if (!World) return;
    const FString Map = World->GetMapName();
    if (Map.Contains(TEXT("Cave")) || Map.Contains(TEXT("Hub"))) return;     // tunnels and the hub: always sheltered

    FVector Centre = FVector::ZeroVector;
    float Surface = 0.f;
    TActorIterator<AZoneActor> ZoneIt(World);
    if (!ZoneIt) return;
    Centre = ZoneIt->GetActorLocation();
    Surface = ZoneIt->GetSurfaceZ();

    constexpr int32 Rays = 24;
    constexpr float MaxFetch = 300000.f;      // 3 km of open water is as rough as it gets
    const FVector From(Centre.X, Centre.Y, Surface + 20.f);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SeaFetch), false);
    float Sum = 0.f, Nearest = MaxFetch;
    for (int32 i = 0; i < Rays; ++i)
    {
        const float A = i * (2.f * PI / Rays);
        const FVector To = From + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * MaxFetch;
        FHitResult Hit;
        const float D = World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params) ? Hit.Distance : MaxFetch;
        Sum += D;
        Nearest = FMath::Min(Nearest, D);
    }
    const float MeanFetch = Sum / Rays;
    // Fetch 600 m or less: calm. Fetch 2.4 km or more: full storm swell.
    const float Fetch = FMath::Clamp((MeanFetch - 60000.f) / 180000.f, 0.f, 1.f);
    // Standing near the shore also calms the water, however far the open water reaches
    const float Offshore = FMath::Clamp((Nearest - 5000.f) / 40000.f, 0.f, 1.f);
    AutoSeaState = Fetch * FMath::Lerp(0.5f, 1.f, Offshore);
    UE_LOG(LogWaterAtmosphere, Log, TEXT("Sea state %.2f (mean fetch %.0f m, nearest shore %.0f m)"), AutoSeaState, MeanFetch / 100.f, Nearest / 100.f);
}

void UWaterAtmosphereSubsystem::ApplySurfaceType()
{
    AppliedSurfaceLevel = SeaState > 0.7f ? 2 : SeaState > 0.3f ? 1 : 0;
    UWorld* World = GetWorld();
    if (!World) return;
    UMaterialInterface* Storm = nullptr;
    if (AppliedSurfaceLevel == 2) Storm = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_WaterSurface_Storm.MI_WaterSurface_Storm"));
    else if (AppliedSurfaceLevel == 1) Storm = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/MI_WaterSurface_Choppy.MI_WaterSurface_Choppy"));
    for (TActorIterator<AZoneActor> It(World); It; ++It)
    {
        It->SurfaceMaterialOverride = Storm;
        It->UpdateSurface();
    }
}

void UWaterAtmosphereSubsystem::ApplyToFog(float HeadZ)
{
    UExponentialHeightFogComponent* F = Fog.Get();
    if (!F) return;

    const UWaterAtmosphereSettings* Settings = GetDefault<UWaterAtmosphereSettings>();

    // Visibility -> density. Height fog thins as exp2(-Falloff/1000 * (Z - FogZ)); correct for
    // where the head is relative to the fog actor so visibility AT THE HEAD matches the target,
    // while the water still thickens below the diver and clears toward the surface.
    FFogValues Water;
    Water.HeightFalloff = Settings->WaterFogHeightFalloff;
    const float FogZ = F->GetComponentLocation().Z;
    const float Exponent = FMath::Clamp(Water.HeightFalloff / 1000.f * (HeadZ - FogZ), -60.f, 60.f);
    Water.Density = Settings->VisibilityToDensity / FMath::Max(CurVisibility, 0.1f) * FMath::Exp2(Exponent);
    Water.SecondDensity = 0.f;
    Water.MaxOpacity = 1.f;
    Water.StartDistance = 0.f;
    Water.Inscattering = CurColor * Settings->FogLuminanceScale;
    Water.Directional = FLinearColor::Black;       // no sun glare through the water
    Water.SkyContribution = FLinearColor::Black;   // sky atmosphere must not brighten the water

    FFogValues Wanted = (CurBlend >= 1.f) ? Water
                      : (CurBlend <= 0.f) ? AirFog
                      : FFogValues::Lerp(AirFog, Water, CurBlend);
    if (bDevNoFog) { Wanted.Density = 0.f; Wanted.SecondDensity = 0.f; }

    if (!bFogWritten || Wanted.DiffersFrom(LastFog, Settings->PushThreshold))
    {
        WriteFog(*F, Wanted);
        LastFog = Wanted;
        bFogWritten = true;
        ++FogWrites;
    }
}

UWaterAtmosphereSubsystem::FFogValues UWaterAtmosphereSubsystem::ReadFog(const UExponentialHeightFogComponent& C) const
{
    FFogValues V;
    V.Density = C.FogDensity;
    V.HeightFalloff = C.FogHeightFalloff;
    V.SecondDensity = C.SecondFogData.FogDensity;
    V.MaxOpacity = C.FogMaxOpacity;
    V.StartDistance = C.StartDistance;
    V.Inscattering = C.FogInscatteringLuminance;
    V.Directional = C.DirectionalInscatteringLuminance;
    V.SkyContribution = C.SkyAtmosphereAmbientContributionColorScale;
    return V;
}

void UWaterAtmosphereSubsystem::WriteFog(UExponentialHeightFogComponent& C, const FFogValues& V)
{
    // Write the fields directly and dirty the render state once, rather than once per setter
    C.FogDensity = V.Density;
    C.FogHeightFalloff = V.HeightFalloff;
    C.SecondFogData.FogDensity = V.SecondDensity;
    C.FogMaxOpacity = V.MaxOpacity;
    C.StartDistance = V.StartDistance;
    C.FogInscatteringLuminance = V.Inscattering;
    C.DirectionalInscatteringLuminance = V.Directional;
    C.SkyAtmosphereAmbientContributionColorScale = V.SkyContribution;
    C.MarkRenderStateDirty();
}

void UWaterAtmosphereSubsystem::ApplyToMPC()
{
    UMaterialParameterCollectionInstance* Inst = MPCInstance.Get();
    if (!Inst) return;

    const UWaterAtmosphereSettings* Settings = GetDefault<UWaterAtmosphereSettings>();
    bool bAllFound = true;
    bool bWrote = false;

    if (CurBlend != LastMPCBlend)
    {
        bAllFound &= Inst->SetScalarParameterValue(Settings->BlendParamName, CurBlend);
        LastMPCBlend = CurBlend;
        bWrote = true;
    }
    if (FMath::Abs(SurfaceZ - LastMPCSurfaceZ) > 0.5f)
    {
        bAllFound &= Inst->SetScalarParameterValue(Settings->SurfaceParamName, SurfaceZ);
        LastMPCSurfaceZ = SurfaceZ;
        bWrote = true;
    }
    if (ColorDiffers(CurColor, LastMPCColor, 0.002f))
    {
        bAllFound &= Inst->SetVectorParameterValue(Settings->FogColorParamName, CurColor);
        LastMPCColor = CurColor;
        bWrote = true;
    }
    const float EffVisibility = bDevNoFog ? 1000000.f : CurVisibility;
    if (ScalarDiffers(EffVisibility, LastMPCVisibility, 0.002f, 0.1f))
    {
        bAllFound &= Inst->SetScalarParameterValue(Settings->VisibilityParamName, EffVisibility);
        LastMPCVisibility = EffVisibility;
        bWrote = true;
    }

    if (bWrote) ++MPCWrites;
    if (!bAllFound && !bWarnedMissingParams)
    {
        bWarnedMissingParams = true;
        UE_LOG(LogWaterAtmosphere, Warning,
               TEXT("%s is missing a parameter. It needs scalars %s, %s, %s and vector %s (see the fog plan, step 1)."),
               *GetNameSafe(MPC), *Settings->BlendParamName.ToString(), *Settings->SurfaceParamName.ToString(),
               *Settings->VisibilityParamName.ToString(), *Settings->FogColorParamName.ToString());
    }
}

// ---- Status ----

FString UWaterAtmosphereSubsystem::DescribeStatus() const
{
    const UWorld* World = GetWorld();
    const double Elapsed = World ? FMath::Max(World->GetTimeSeconds() - StartTime, 0.001) : 1.0;

    FString Out;
    Out += FString::Printf(TEXT("Head: %s   zone: %s   head depth %.2f m   surface Z %.0f\n"),
                           *LastHead.ToCompactString(), ZoneName.IsNone() ? TEXT("NONE (not over any zone)") : *ZoneName.ToString(),
                           HeadDepthM, SurfaceZ);
    Out += FString::Printf(TEXT("Underwater: target %.0f  blend %.2f   surface crossings %d\n"), TargetBlend, CurBlend, SurfaceCrossings);
    Out += FString::Printf(TEXT("Air fog (level's own, used above water): density %.4f  falloff %.3f%s\n"),
                           AirFog.Density, AirFog.HeightFalloff,
                           AirFog.Density > GetDefault<UWaterAtmosphereSettings>()->DenseAirFogWarning ? TEXT("  [DENSE - lower it on the fog actor]") : TEXT(""));
    Out += FString::Printf(TEXT("Habitat: %s%s\n"), *Mix.ToString(), HabitatMap.IsValid() ? TEXT("") : TEXT("  [no habitat map in level]"));
    Out += FString::Printf(TEXT("Visibility: zone %.1f m -> target %.1f m -> current %.1f m%s\n"),
                           ZoneVisibility, TargetVisibility, CurVisibility,
                           VisibilityOverride > 0.f ? *FString::Printf(TEXT("  [OVERRIDE %.1f m]"), VisibilityOverride) : TEXT(""));
    Out += FString::Printf(TEXT("Colour: current %s (sRGB #%s)\n"), *CurColor.ToString(), *CurColor.ToFColor(true).ToHex());
    Out += FString::Printf(TEXT("Fog: %s   density %.4f  falloff %.3f   writes %d (%.2f/s)   MPC writes %d"),
                           Fog.IsValid() ? *GetNameSafe(Fog->GetOwner()) : TEXT("NONE"),
                           LastFog.Density, LastFog.HeightFalloff, FogWrites, FogWrites / Elapsed, MPCWrites);
    return Out;
}

void UWaterAtmosphereSubsystem::ShowDebug() const
{
    SwimDebug::Screen(SwimDebug::MsgKey::Underwater, FColor::Cyan,
        FString::Printf(TEXT("UnderwaterBlend: %.3f (target %.0f)"), CurBlend, TargetBlend));
    SwimDebug::Screen(SwimDebug::MsgKey::WaterFog, CurColor.ToFColor(true),
        FString::Printf(TEXT("Water: %s  %.1f m deep  vis %.1f m (target %.1f)  fog writes %d"),
                        ZoneName.IsNone() ? TEXT("no zone") : *ZoneName.ToString(), HeadDepthM,
                        CurVisibility, TargetVisibility, FogWrites));
}

// ---- Console commands: Water.Status, Water.Override ----

namespace
{
    UWorld* FindWaterPlayWorld(UWorld* Given)
    {
        if (Given && (Given->WorldType == EWorldType::PIE || Given->WorldType == EWorldType::Game))
        {
            return Given;
        }
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                if (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
                {
                    if (UWorld* W = Context.World()) return W;
                }
            }
        }
        return nullptr;
    }

    UWaterAtmosphereSubsystem* FindWater(UWorld* Given)
    {
        UWorld* World = FindWaterPlayWorld(Given);
        UWaterAtmosphereSubsystem* Water = World ? World->GetSubsystem<UWaterAtmosphereSubsystem>() : nullptr;
        if (!Water)
        {
            UE_LOG(LogWaterAtmosphere, Warning, TEXT("Run Water.* commands while playing."));
        }
        return Water;
    }
}

static FAutoConsoleCommandWithWorld GWaterStatusCommand(
    TEXT("Water.Status"),
    TEXT("Prints the water fog state: zone, head depth, habitat mix, visibility, colour and fog write counts"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (UWaterAtmosphereSubsystem* Water = FindWater(World))
        {
            const FString Status = Water->DescribeStatus();
            UE_LOG(LogWaterAtmosphere, Log, TEXT("Water.Status\n%s"), *Status);
#if !UE_BUILD_SHIPPING
            if (GEngine)
            {
                // A command's answer: shown even with Swim.Debug off
                GEngine->AddOnScreenDebugMessage(INDEX_NONE, 8.f, FColor::Cyan, Status);
            }
#endif
        }
    }));

static FAutoConsoleCommandWithWorldAndArgs GWaterOverrideCommand(
    TEXT("Water.Override"),
    TEXT("Water.Override <metres>: force underwater visibility (for calibrating against 5/10/20 m markers). 0 = off."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (UWaterAtmosphereSubsystem* Water = FindWater(World))
        {
            const float Metres = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.f;
            Water->SetVisibilityOverride(Metres);
            UE_LOG(LogWaterAtmosphere, Log, TEXT("Water.Override %s"),
                   Metres > 0.f ? *FString::Printf(TEXT("%.1f m"), Metres) : TEXT("off"));
        }
    }));

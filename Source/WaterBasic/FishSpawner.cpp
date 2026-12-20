#include "FishSpawner.h"
#include "FishBase.h"
#include "FishSpeciesData.h"
#include "ZoneSubsystem.h"
#include "SwimDebug.h"
#include "Components/BoxComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "HabitatPoints.h"     // shared PCG habitat-point reader (also used by AWaterHabitatMap)

DEFINE_LOG_CATEGORY_STATIC(LogFishSpawner, Log, All);

// Why candidate points were thrown away. Logged after every spawn so an empty spawner explains itself.
struct FFishSpawnRejects
{
    int32 NoBandOverlap = 0;    // species' depth band and the box never overlap at that X/Y
    int32 OutsideBox = 0;
    int32 OutsideDepthBand = 0;
    int32 Seabed = 0;           // buried, on land, or closer than MinHeightAboveSeabed
    int32 NoSpeciesForHabitat = 0;  // baked point whose habitat no listed species uses
    FString FirstSeabedHit;     // what the seabed trace hit first, e.g. the landscape or a volume
    TMap<FString, FIntPoint> SpeciesGroups;   // per species: X = groups picked, Y = groups that found no point

    void Picked(const UFishSpeciesData* Species)  { SpeciesGroups.FindOrAdd(Species->GetLabel()).X++; }
    void NoPoint(const UFishSpeciesData* Species) { SpeciesGroups.FindOrAdd(Species->GetLabel()).Y++; }

    // e.g. "groups picked/failed: Manini 6/0, Humuhumu 2/0, Potter's angelfish 1/1"
    FString SpeciesToString() const
    {
        FString Out = TEXT("groups picked/failed:");
        for (const TPair<FString, FIntPoint>& Pair : SpeciesGroups)
        {
            Out += FString::Printf(TEXT(" %s %d/%d,"), *Pair.Key, Pair.Value.X, Pair.Value.Y);
        }
        Out.RemoveFromEnd(TEXT(","));
        return Out;
    }

    FString ToString() const
    {
        return FString::Printf(TEXT("rejected points: no band/box overlap=%d, outside box=%d, outside depth band=%d, seabed=%d, no species for habitat=%d%s"),
                               NoBandOverlap, OutsideBox, OutsideDepthBand, Seabed, NoSpeciesForHabitat,
                               FirstSeabedHit.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" (first seabed hit: %s)"), *FirstSeabedHit));
    }
};

AFishSpawner::AFishSpawner()
{
    PrimaryActorTick.bCanEverTick = true;     // proximity spawning (and the debug box)

    Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
    SetRootComponent(Box);
    Box->SetBoxExtent(FVector(1000.f, 1000.f, 400.f));
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Box->ShapeColor = FColor(255, 140, 0);    // orange, so it doesn't look like a zone

    FishClass = AFishBase::StaticClass();
}

void AFishSpawner::BeginPlay()
{
    Super::BeginPlay();
    if (bSpawnOnBeginPlay && !bProximitySpawning)
    {
        SpawnFish();
    }
}

float AFishSpawner::GetFootprintAreaSqM() const
{
    const FVector Extent = Box->GetScaledBoxExtent();          // half-size in cm, includes actor scale
    return (2.f * Extent.X) * (2.f * Extent.Y) / 10000.f;      // cm2 -> m2
}

float AFishSpawner::EstimateWaterFraction() const
{
    const UWorld* World = GetWorld();
    if (!World) return 1.f;

    // A 16 x 16 grid over the footprint: 256 short traces, done once per spawn, not per frame
    constexpr int32 Grid = 16;
    const FTransform& BoxTransform = Box->GetComponentTransform();
    const FVector Extent = Box->GetUnscaledBoxExtent();

    FCollisionQueryParams Params(SCENE_QUERY_STAT(FishSpawnWaterArea), false, this);
    for (const TObjectPtr<AActor>& Ignored : SeabedTraceIgnore)
    {
        if (Ignored) Params.AddIgnoredActor(Ignored.Get());
    }

    int32 Wet = 0;
    for (int32 i = 0; i < Grid; ++i)
    {
        for (int32 j = 0; j < Grid; ++j)
        {
            // Cell centres, in box space so rotated boxes work
            const FVector Local(-Extent.X + (i + 0.5f) * 2.f * Extent.X / Grid,
                                -Extent.Y + (j + 0.5f) * 2.f * Extent.Y / Grid, 0.f);
            const FVector P = BoxTransform.TransformPosition(Local);
            const float SurfaceZ = GetSurfaceZAt(P);

            // Wet if nothing solid between high above and MinWaterDepth below the surface
            FHitResult Hit;
            const bool bBlocked = World->LineTraceSingleByChannel(Hit,
                FVector(P.X, P.Y, SurfaceZ + 20000.f), FVector(P.X, P.Y, SurfaceZ - MinWaterDepth),
                ECC_Visibility, Params);
            if (!bBlocked) ++Wet;
        }
    }
    return float(Wet) / float(Grid * Grid);
}

int32 AFishSpawner::GetTargetFishCount() const
{
    if (CountMode == EFishCountMode::Fixed)
    {
        return MaxFish;
    }
    float Area = GetFootprintAreaSqM();
    if (bCountWaterAreaOnly)
    {
        Area *= EstimateWaterFraction();
    }
    const int32 FromArea = FMath::RoundToInt(Area / 1000.f * FishPer1000SqM);
    return FMath::Clamp(FromArea, 0, MaxFish);
}

void AFishSpawner::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);

    // Live readout while you drag or scale the box in the editor.
    // (Outside Play there are no zones, so the surface is FallbackSurfaceZ; with sea level at Z = 0 that matches.)
    if (CountMode == EFishCountMode::Fixed)
    {
        TargetPreview = FString::Printf(TEXT("%d fish (fixed)"), MaxFish);
        return;
    }
    const float Area = GetFootprintAreaSqM();
    const float Water = bCountWaterAreaOnly ? EstimateWaterFraction() : 1.f;
    const int32 Raw = FMath::RoundToInt(Area * Water / 1000.f * FishPer1000SqM);
    TargetPreview = FString::Printf(TEXT("~%d fish (%.0f m2, %.0f%% water)%s"),
                                    FMath::Min(Raw, MaxFish), Area, Water * 100.f,
                                    Raw > MaxFish ? *FString::Printf(TEXT(" - capped by MaxFish, area alone gives %d"), Raw) : TEXT(""));
}

int32 AFishSpawner::GetLiveFishCount() const
{
    int32 Count = 0;
    for (const TWeakObjectPtr<AFishBase>& Weak : SpawnedFish)
    {
        if (Weak.IsValid()) ++Count;
    }
    return Count;
}

float AFishSpawner::GetSurfaceZAt(const FVector& Point) const
{
    if (const UWorld* World = GetWorld())
    {
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            FWaterSample Water;
            if (Zones->QueryWater(Point, Water))
            {
                return Water.SurfaceZ;
            }
        }
    }
    return FallbackSurfaceZ;
}

float AFishSpawner::GetGroupPickWeight(const FFishSpawnEntry& Entry, bool bUseHabitat, EFishHabitat Habitat) const
{
    if (!Entry.Species) return 0.f;

    float W = Entry.Species->SpawnWeight * Entry.WeightMultiplier;
    if (bUseHabitat)
    {
        W *= Entry.Species->GetHabitatWeight(Habitat);
    }

    // Each pick spawns a whole group. Picking a species 1/GroupSize as often cancels that out:
    // fish per species = picks x group size = (Weight / GroupSize) x GroupSize = Weight.
    if (WeightMode == EFishWeightMode::PerFish)
    {
        W /= Entry.Species->GetAverageGroupSize();
    }
    return FMath::Max(0.f, W);
}

UFishSpeciesData* AFishSpawner::PickWeighted(bool bUseHabitat, EFishHabitat Habitat) const
{
    float Total = 0.f;
    for (const FFishSpawnEntry& Entry : SpeciesList)
    {
        Total += GetGroupPickWeight(Entry, bUseHabitat, Habitat);
    }
    if (Total <= 0.f) return nullptr;

    // Roll a number along the total, then walk the list until we pass it
    float Roll = FMath::FRandRange(0.f, Total);
    UFishSpeciesData* Last = nullptr;
    for (const FFishSpawnEntry& Entry : SpeciesList)
    {
        const float W = GetGroupPickWeight(Entry, bUseHabitat, Habitat);
        if (W <= 0.f) continue;
        Last = Entry.Species;
        if (Roll <= W) return Entry.Species;
        Roll -= W;
    }
    return Last;   // float rounding can leave a sliver past the end; give it to the last valid entry
}

UFishSpeciesData* AFishSpawner::PickSpecies() const
{
    return PickWeighted(/*bUseHabitat=*/false, EFishHabitat::Unknown);
}

FString AFishSpawner::DescribeExpectedShares() const
{
    // Expected fish per species is proportional to (group picks) x (average group size)
    TArray<TPair<FString, float>> Fish;
    float Total = 0.f;
    for (const FFishSpawnEntry& Entry : SpeciesList)
    {
        if (!Entry.Species) continue;
        const float F = GetGroupPickWeight(Entry, false, EFishHabitat::Unknown) * Entry.Species->GetAverageGroupSize();
        Fish.Emplace(Entry.Species->GetLabel(), F);
        Total += F;
    }
    FString Out = FString::Printf(TEXT("expected fish share (%s weights):"),
                                  WeightMode == EFishWeightMode::PerFish ? TEXT("per-fish") : TEXT("per-group"));
    for (const TPair<FString, float>& Pair : Fish)
    {
        Out += FString::Printf(TEXT(" %s %.0f%%,"), *Pair.Key, Total > 0.f ? 100.f * Pair.Value / Total : 0.f);
    }
    Out.RemoveFromEnd(TEXT(","));
    return Out;
}

bool AFishSpawner::IsInsideBox(const FVector& Point, bool bIgnoreHeight) const
{
    const FVector Local = Box->GetComponentTransform().InverseTransformPosition(Point);
    const FVector Extent = Box->GetUnscaledBoxExtent();
    return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y
        && (bIgnoreHeight || FMath::Abs(Local.Z) <= Extent.Z);
}

bool AFishSpawner::IsValidFishPoint(const UFishSpeciesData* Species, const FVector& Point, FFishSpawnRejects* Rejects, bool bRequireInBox) const
{
    if (!Species) return false;

    // 1. Inside the box (also covers group members scattered outside it)
    if (bRequireInBox && !IsInsideBox(Point, /*bIgnoreHeight=*/false))
    {
        if (Rejects) ++Rejects->OutsideBox;
        return false;
    }

    // 2. Inside the species' depth band
    const float SurfaceZ = GetSurfaceZAt(Point);
    if (!Species->IsDepthPreferred(SurfaceZ - Point.Z))
    {
        if (Rejects) ++Rejects->OutsideDepthBand;
        return false;
    }

    // 3. Not under the seabed and not too close to it. One trace straight down from high above
    //    (so land that sticks out of the water is caught too) to MinHeightAboveSeabed below the point.
    //    A blocking hit means the point is buried, on land, or too close.
    //
    //    Traced on the Visibility CHANNEL, not by object type: an object-type query also hits volumes
    //    (the PCG volume's brush counts as WorldStatic), which would reject every point inside it.
    //    A channel trace only stops on things that block Visibility: landscape, rocks, coral.
    const FVector Start(Point.X, Point.Y, FMath::Max(SurfaceZ, Point.Z) + 20000.f);
    const FVector End(Point.X, Point.Y, Point.Z - Species->MinHeightAboveSeabed);
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(FishSpawnSeabed), /*bTraceComplex=*/false, this);
    for (const TObjectPtr<AActor>& Ignored : SeabedTraceIgnore)
    {
        if (Ignored) Params.AddIgnoredActor(Ignored.Get());
    }
    if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
    {
        if (const APawn* Pawn = PC->GetPawn()) Params.AddIgnoredActor(Pawn);   // the swimmer is not seabed
    }
    if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
    {
        if (Rejects)
        {
            ++Rejects->Seabed;
            if (Rejects->FirstSeabedHit.IsEmpty())
            {
                Rejects->FirstSeabedHit = FString::Printf(TEXT("%s / %s at Z=%.0f"),
                    *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.ImpactPoint.Z);
            }
        }
        return false;
    }
    return true;
}

bool AFishSpawner::FindSpawnPoint(const UFishSpeciesData* Species, FVector& OutPoint, FFishSpawnRejects& Rejects) const
{
    const FTransform& BoxTransform = Box->GetComponentTransform();
    const FVector Extent = Box->GetUnscaledBoxExtent();

    for (int32 Attempt = 0; Attempt < MaxAttemptsPerGroup; ++Attempt)
    {
        // Random X/Y in the box footprint (box space, so rotated boxes work)
        const FVector LocalXY(FMath::FRandRange(-Extent.X, Extent.X), FMath::FRandRange(-Extent.Y, Extent.Y), 0.f);
        FVector Candidate = BoxTransform.TransformPosition(LocalXY);

        // Pick Z from the overlap of the depth band and the box's height at this spot,
        // instead of hoping a random Z lands in the band
        const float SurfaceZ = GetSurfaceZAt(Candidate);
        const float BandTop    = SurfaceZ - FMath::Min(Species->PreferredDepthMin, Species->PreferredDepthMax);
        const float BandBottom = SurfaceZ - FMath::Max(Species->PreferredDepthMin, Species->PreferredDepthMax);
        const float BoxTop    = BoxTransform.TransformPosition(FVector(LocalXY.X, LocalXY.Y,  Extent.Z)).Z;
        const float BoxBottom = BoxTransform.TransformPosition(FVector(LocalXY.X, LocalXY.Y, -Extent.Z)).Z;

        const float Top    = FMath::Min(BandTop, FMath::Max(BoxTop, BoxBottom));
        const float Bottom = FMath::Max(BandBottom, FMath::Min(BoxTop, BoxBottom));
        if (Bottom > Top)              // band and box don't overlap here
        {
            ++Rejects.NoBandOverlap;
            continue;
        }

        Candidate.Z = FMath::FRandRange(Bottom, Top);
        if (IsValidFishPoint(Species, Candidate, &Rejects))
        {
            OutPoint = Candidate;
            return true;
        }
    }
    return false;
}

AFishBase* AFishSpawner::SpawnOne(UFishSpeciesData* Species, const FVector& Location)
{
    UWorld* World = GetWorld();
    if (!World || !FishClass) return nullptr;

    const FTransform Transform(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Location);

    // Deferred: the fish is created but BeginPlay waits until FinishSpawning, so Species is
    // already set when the fish picks its size, sets its mesh and registers.
    AFishBase* Fish = World->SpawnActorDeferred<AFishBase>(FishClass, Transform, this, nullptr,
                                                           ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Fish) return nullptr;

    Fish->Species = Species;
    Fish->FinishSpawning(Transform);

    SpawnedFish.Add(Fish);
    return Fish;
}

UFishSpeciesData* AFishSpawner::PickSpeciesForHabitat(EFishHabitat Habitat) const
{
    return PickWeighted(/*bUseHabitat=*/true, Habitat);
}

bool AFishSpawner::FindPointAbove(const UFishSpeciesData* Species, const FVector& SeabedPoint, FVector& OutPoint, FFishSpawnRejects& Rejects) const
{
    // The water column above this seabed point that suits the species:
    // inside its depth band, and at least MinHeightAboveSeabed above the seabed.
    const float SurfaceZ = GetSurfaceZAt(SeabedPoint);
    const float Top    = SurfaceZ - FMath::Min(Species->PreferredDepthMin, Species->PreferredDepthMax);
    const float Bottom = FMath::Max(SurfaceZ - FMath::Max(Species->PreferredDepthMin, Species->PreferredDepthMax),
                                    SeabedPoint.Z + Species->MinHeightAboveSeabed);
    if (Bottom > Top)
    {
        ++Rejects.NoBandOverlap;     // water too shallow (or too deep) here for this species
        return false;
    }

    // A few tries in case coral or a rock overhangs part of the column
    for (int32 Attempt = 0; Attempt < 5; ++Attempt)
    {
        const FVector Candidate(SeabedPoint.X, SeabedPoint.Y, FMath::FRandRange(Bottom, Top));
        if (IsValidFishPoint(Species, Candidate, &Rejects, /*bRequireInBox=*/false))
        {
            OutPoint = Candidate;
            return true;
        }
    }
    return false;
}

int32 AFishSpawner::SpawnGroup(UFishSpeciesData* Species, const FVector& Center, int32 Remaining, bool bRequireInBox,
                               TMap<FString, int32>& PerSpecies)
{
    int32 Count = 0;
    const int32 GroupSize = FMath::Min(Species->GetRandomGroupSize(), Remaining);
    for (int32 i = 0; i < GroupSize; ++i)
    {
        // First fish at the centre, the rest scattered around it. A member whose own spot is
        // invalid (outside the band, in a rock) falls back to the centre point.
        FVector Location = Center;
        if (i > 0 && Species->GroupRadius > 0.f)
        {
            const FVector Scattered = Center + FMath::VRand() * FMath::FRandRange(0.f, Species->GroupRadius);
            if (IsValidFishPoint(Species, Scattered, nullptr, bRequireInBox)) Location = Scattered;
        }

        if (SpawnOne(Species, Location))
        {
            ++Count;
            PerSpecies.FindOrAdd(Species->GetLabel())++;
        }
    }
    return Count;
}

void AFishSpawner::SpawnGuaranteedGroups(int32& Remaining, int32& Spawned, TMap<FString, int32>& PerSpecies,
                                         FFishSpawnRejects& Rejects)
{
    // Species that already have live fish from this spawner (e.g. a Respawn top-up) don't need another
    TSet<const UFishSpeciesData*> AlreadyLive;
    for (const TWeakObjectPtr<AFishBase>& Weak : SpawnedFish)
    {
        if (const AFishBase* F = Weak.Get()) AlreadyLive.Add(F->GetSpecies());
    }

    TSet<const UFishSpeciesData*> Done;     // a species listed twice only gets one guarantee
    for (const FFishSpawnEntry& Entry : SpeciesList)
    {
        UFishSpeciesData* Species = Entry.Species;
        if (Remaining <= 0) break;
        if (!Species || Done.Contains(Species) || AlreadyLive.Contains(Species)) continue;
        if (Species->SpawnWeight * Entry.WeightMultiplier <= 0.f) continue;   // switched off on purpose
        Done.Add(Species);

        FVector Center;
        bool bFound = false;
        bool bOutsideHabitat = false;

        // PCG mode: a baked point whose habitat this species uses, tried in random order
        if (Source == EFishSpawnSource::BakedPCGPoints && BakedPoints.Num() > 0)
        {
            TArray<int32> Usable;
            for (int32 i = 0; i < BakedPoints.Num(); ++i)
            {
                const FFishSpawnPoint& P = BakedPoints[i];
                if (Species->GetHabitatWeight(P.Habitat) <= 0.f) continue;
                if (bOnlyPointsInsideBox && !IsInsideBox(P.Location, /*bIgnoreHeight=*/true)) continue;
                Usable.Add(i);
            }
            for (int32 Try = 0; Try < 30 && Usable.Num() > 0 && !bFound; ++Try)
            {
                const int32 Pick = FMath::RandRange(0, Usable.Num() - 1);
                bFound = FindPointAbove(Species, BakedPoints[Usable[Pick]].Location, Center, Rejects);
                Usable.RemoveAtSwap(Pick);
            }
        }

        // Box mode, or PCG mode with none of its habitat here: any valid spot in the box
        if (!bFound && (Source == EFishSpawnSource::Box || bGuaranteeIgnoresHabitatIfNeeded))
        {
            bFound = FindSpawnPoint(Species, Center, Rejects);
            bOutsideHabitat = bFound && Source == EFishSpawnSource::BakedPCGPoints;
        }

        Rejects.Picked(Species);
        if (!bFound)
        {
            Rejects.NoPoint(Species);
            UE_LOG(LogFishSpawner, Warning, TEXT("%s: could not guarantee a group of %s (no valid spot for its depth band%s)"),
                   *GetName(), *Species->GetLabel(),
                   Source == EFishSpawnSource::BakedPCGPoints ? TEXT(" / habitat") : TEXT(""));
            continue;
        }

        const int32 N = SpawnGroup(Species, Center, Remaining, /*bRequireInBox=*/Source == EFishSpawnSource::Box, PerSpecies);
        Spawned += N;
        Remaining -= N;
        UE_LOG(LogFishSpawner, Log, TEXT("%s: guaranteed group of %d %s%s"), *GetName(), N, *Species->GetLabel(),
               bOutsideHabitat ? TEXT(" (placed outside its habitat: none under this spawner)") : TEXT(""));
    }
}

void AFishSpawner::SpawnFromBox(int32& Remaining, int32& Spawned, int32& FailedGroups,
                                TMap<FString, int32>& PerSpecies, FFishSpawnRejects& Rejects)
{
    // A safety cap so a spawner whose box never overlaps a depth band can't loop forever
    const int32 MaxGroupTries = FMath::Max(1, Remaining) * 4;

    for (int32 GroupTry = 0; Remaining > 0 && GroupTry < MaxGroupTries; ++GroupTry)
    {
        UFishSpeciesData* Species = PickSpecies();
        if (!Species)
        {
            UE_LOG(LogFishSpawner, Warning, TEXT("%s: SpeciesList has no species with weight > 0"), *GetName());
            return;
        }

        Rejects.Picked(Species);
        FVector Center;
        if (!FindSpawnPoint(Species, Center, Rejects))
        {
            Rejects.NoPoint(Species);
            ++FailedGroups;
            continue;
        }

        const int32 N = SpawnGroup(Species, Center, Remaining, /*bRequireInBox=*/true, PerSpecies);
        Spawned += N;
        Remaining -= N;
    }
}

void AFishSpawner::SpawnFromBakedPoints(int32& Remaining, int32& Spawned, int32& FailedGroups,
                                        TMap<FString, int32>& PerSpecies, FFishSpawnRejects& Rejects)
{
    if (BakedPoints.Num() == 0)
    {
        UE_LOG(LogFishSpawner, Warning, TEXT("%s: Source is BakedPCGPoints but nothing is baked. Generate the PCG volume, ")
                                        TEXT("then press 'Bake Spawn Points From PCG' on this spawner."), *GetName());
        return;
    }

    // Visit points in random order, each at most once, so fish spread over the whole area
    TArray<int32> Order;
    Order.Reserve(BakedPoints.Num());
    for (int32 i = 0; i < BakedPoints.Num(); ++i) Order.Add(i);
    for (int32 i = Order.Num() - 1; i > 0; --i)      // Fisher-Yates shuffle
    {
        Order.Swap(i, FMath::RandRange(0, i));
    }

    for (int32 Index : Order)
    {
        if (Remaining <= 0) break;
        const FFishSpawnPoint& Point = BakedPoints[Index];

        // The box may have moved since the bake
        if (bOnlyPointsInsideBox && !IsInsideBox(Point.Location, /*bIgnoreHeight=*/true))
        {
            ++Rejects.OutsideBox;
            continue;
        }

        UFishSpeciesData* Species = PickSpeciesForHabitat(Point.Habitat);
        if (!Species)
        {
            ++Rejects.NoSpeciesForHabitat;
            continue;
        }

        Rejects.Picked(Species);
        FVector Center;
        if (!FindPointAbove(Species, Point.Location, Center, Rejects))
        {
            Rejects.NoPoint(Species);
            ++FailedGroups;
            continue;
        }

        const int32 N = SpawnGroup(Species, Center, Remaining, /*bRequireInBox=*/false, PerSpecies);
        Spawned += N;
        Remaining -= N;
    }
}

int32 AFishSpawner::SpawnFish()
{
    SpawnedFish.RemoveAll([](const TWeakObjectPtr<AFishBase>& W) { return !W.IsValid(); });

    if (!FishClass)
    {
        UE_LOG(LogFishSpawner, Warning, TEXT("%s: no FishClass set"), *GetName());
        return 0;
    }

    const int32 Target = GetTargetFishCount();
    int32 Remaining = Target - GetLiveFishCount();
    int32 Spawned = 0;
    int32 FailedGroups = 0;
    TMap<FString, int32> PerSpecies;
    FFishSpawnRejects Rejects;

    // Guarantees first, so the random fill can't use up the target before a rare species gets its group
    if (bGuaranteeEverySpecies)
    {
        SpawnGuaranteedGroups(Remaining, Spawned, PerSpecies, Rejects);
    }

    if (Source == EFishSpawnSource::BakedPCGPoints)
    {
        SpawnFromBakedPoints(Remaining, Spawned, FailedGroups, PerSpecies, Rejects);
    }
    else
    {
        SpawnFromBox(Remaining, Spawned, FailedGroups, PerSpecies, Rejects);
    }

    FString Summary;
    for (const TPair<FString, int32>& Pair : PerSpecies)
    {
        Summary += FString::Printf(TEXT(" %s=%d"), *Pair.Key, Pair.Value);
    }
    const FString Line = FString::Printf(TEXT("%s [%s]: spawned %d fish (%d live / target %d), %d groups found no valid point.%s"),
                                         *GetName(), Source == EFishSpawnSource::BakedPCGPoints ? TEXT("PCG points") : TEXT("box"), Spawned, GetLiveFishCount(), Target, FailedGroups, *Summary);
    UE_LOG(LogFishSpawner, Log, TEXT("%s"), *Line);
    UE_LOG(LogFishSpawner, Log, TEXT("%s: %s"), *GetName(), *Rejects.ToString());
    UE_LOG(LogFishSpawner, Log, TEXT("%s: %s"), *GetName(), *Rejects.SpeciesToString());
    UE_LOG(LogFishSpawner, Log, TEXT("%s: %s%s"), *GetName(), *DescribeExpectedShares(),
           Source == EFishSpawnSource::BakedPCGPoints ? TEXT(" (before habitat; PCG mode also depends on which habitats are under the box)") : TEXT(""));

    // Box and surface heights, so a box that sits in the wrong place is obvious
    const FBox Bounds = Box->Bounds.GetBox();
    UE_LOG(LogFishSpawner, Log, TEXT("%s: box Z %.0f to %.0f, water surface at box centre Z=%.0f"),
           *GetName(), Bounds.Min.Z, Bounds.Max.Z, GetSurfaceZAt(Box->GetComponentLocation()));

    if (GEngine)
    {
        const bool bFailed = Spawned == 0 && Target > 0 && GetLiveFishCount() < Target;
        GEngine->AddOnScreenDebugMessage(-1, 10.f, bFailed ? FColor::Red : FColor::Cyan, Line);
        if (bFailed || FailedGroups > 0)
        {
            GEngine->AddOnScreenDebugMessage(-1, 10.f, bFailed ? FColor::Red : FColor::Yellow, Rejects.ToString());
        }
        GEngine->AddOnScreenDebugMessage(-1, 10.f, FColor::Cyan, Rejects.SpeciesToString());
    }
    return Spawned;
}

void AFishSpawner::ClearFish()
{
    for (const TWeakObjectPtr<AFishBase>& Weak : SpawnedFish)
    {
        if (AFishBase* Fish = Weak.Get())
        {
            Fish->Destroy();     // EndPlay runs, so the registry drops it
        }
    }
    SpawnedFish.Empty();
}

void AFishSpawner::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (bProximitySpawning && bSpawnOnBeginPlay && GetWorld() && GetWorld()->IsGameWorld())
    {
        ProximityElapsed += DeltaSeconds;
        ProximityTimer -= DeltaSeconds;
        if (ProximityTimer <= 0.f)
        {
            // Quick at the start so the first view is not empty, then every half second or so
            ProximityTimer = ProximityElapsed < 4.f ? 0.05f : 0.6f;
            TickProximity();
        }
    }

    if (!SwimDebug::IsEnabled()) return;

    // Lines render in VR, unlike screen text
    DrawDebugBox(GetWorld(), Box->GetComponentLocation(), Box->GetScaledBoxExtent(), Box->GetComponentQuat(),
                 Box->ShapeColor, false, -1.f, 0, 2.f);
}

// ---- Proximity spawning ----

void AFishSpawner::TickProximity()
{
    UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn || !FishClass) return;

    FVector ViewLoc = Pawn->GetActorLocation();
    FRotator ViewRot = Pawn->GetControlRotation();
    if (PC->PlayerCameraManager) { ViewLoc = PC->PlayerCameraManager->GetCameraLocation(); ViewRot = PC->PlayerCameraManager->GetCameraRotation(); }
    const FVector Fwd = ViewRot.Vector();

    // Remove fish left far behind, count the ones close by
    SpawnedFish.RemoveAll([](const TWeakObjectPtr<AFishBase>& W) { return !W.IsValid(); });
    int32 Nearby = 0;
    const float DespawnSq = FMath::Square(DespawnDistance);
    const float ActivationSq = FMath::Square(ActivationRadius);
    for (int32 i = SpawnedFish.Num() - 1; i >= 0; --i)
    {
        AFishBase* Fish = SpawnedFish[i].Get();
        if (!Fish) continue;
        const float D2 = FVector::DistSquared(Fish->GetActorLocation(), ViewLoc);
        if (D2 > DespawnSq)
        {
            // Never delete a fish the diver can see (a large one far off in clear water)
            const FVector To = (Fish->GetActorLocation() - ViewLoc).GetSafeNormal();
            if (FVector::DotProduct(To, Fwd) < 0.3f || D2 > DespawnSq * 2.25f)
            {
                Fish->Destroy();
                SpawnedFish.RemoveAtSwap(i);
                continue;
            }
        }
        if (D2 < ActivationSq) ++Nearby;
    }

    // Create up to two groups per pass until the area around the diver is populated
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        if (Nearby >= NearbyTarget || SpawnedFish.Num() >= MaxLiveFish) break;
        if (!TrySpawnNearPlayer(ViewLoc, Fwd, Nearby)) break;
    }
}

bool AFishSpawner::TrySpawnNearPlayer(const FVector& PlayerLoc, const FVector& PlayerFwd, int32& NearbyCount)
{
    const float Now = ProximityElapsed;

    // Species: weighted pick, but one that already has a group in view range is less likely (so the diver meets variety),
    // and a species not spawned for RareRespawnSeconds gets a turn
    UFishSpeciesData* Species = nullptr;
    TMap<const UFishSpeciesData*, int32> Live;
    for (const TWeakObjectPtr<AFishBase>& W : SpawnedFish)
        if (const AFishBase* F = W.Get())
            if (FVector::DistSquared(F->GetActorLocation(), PlayerLoc) < FMath::Square(ActivationRadius)) Live.FindOrAdd(F->GetSpecies())++;

    if (FMath::FRand() < 0.35f)
    {
        UFishSpeciesData* Stale = nullptr; float StalestAge = RareRespawnSeconds;
        for (const FFishSpawnEntry& E : SpeciesList)
        {
            if (!E.Species || GetGroupPickWeight(E, false, EFishHabitat::Unknown) <= 0.f) continue;
            const float* T = LastSpawnTime.Find(E.Species);
            const float Age = T ? Now - *T : 1e6f;
            if (Age > StalestAge) { Stale = E.Species; StalestAge = Age; }
        }
        Species = Stale;
    }
    for (int32 Try = 0; !Species && Try < 6; ++Try)
    {
        UFishSpeciesData* Pick = PickSpecies();
        if (!Pick) return false;
        const int32 Have = Live.FindRef(Pick);
        if (FMath::FRand() < 1.f / (1.f + 1.2f * Have) || Try == 5) Species = Pick;
    }
    if (!Species) return false;

    const bool bHostile = Species->IsHostile();
    // Find a spot in the ring: in the species' depth band, clear of the seabed, inside the box, not in front of the diver's nose
    for (int32 Attempt = 0; Attempt < 10; ++Attempt)
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        const float Dist = FMath::FRandRange(SpawnRingMin, SpawnRingMax);
        FVector Candidate = PlayerLoc + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * Dist;
        const float Surface = GetSurfaceZAt(Candidate);
        const float DMin = FMath::Min(Species->PreferredDepthMin, Species->PreferredDepthMax);
        const float DMax = FMath::Max(Species->PreferredDepthMin, Species->PreferredDepthMax);
        Candidate.Z = Surface - FMath::FRandRange(DMin, DMax);
        const FVector Dir = (Candidate - PlayerLoc).GetSafeNormal();
        if (!bHostile && Dist < SpawnRingMin + 600.f && FVector::DotProduct(Dir, PlayerFwd) > 0.5f) continue;   // keep it out of view
        if (!IsValidFishPoint(Species, Candidate, nullptr, /*bRequireInBox=*/true)) continue;

        TMap<FString, int32> PerSpecies;
        const int32 N = SpawnGroup(Species, Candidate, MaxLiveFish - SpawnedFish.Num(), /*bRequireInBox=*/true, PerSpecies);
        if (N > 0)
        {
            LastSpawnTime.Add(Species, Now);
            NearbyCount += N;
            return true;
        }
    }
    return false;
}

// ---- Baking PCG points (editor only) ----

void AFishSpawner::BakeSpawnPointsFromPCG()
{
#if WITH_EDITOR
    // Reading the PCG output is shared with AWaterHabitatMap; this spawner only filters it
    FHabitatPointRead Read;
    if (!HabitatPoints::ReadFromPCG(PCGSource, PCGOutputPin, Read))
    {
        BakedSummary = Read.Error;
        UE_LOG(LogFishSpawner, Warning, TEXT("%s: %s"), *GetName(), *BakedSummary);
        return;
    }

    TArray<FFishSpawnPoint> NewPoints;
    NewPoints.Reserve(Read.Points.Num());
    TMap<FString, int32> PerHabitat;
    const int32 Untagged = Read.Untagged;
    const int32 DataCount = Read.DataCount;
    int32 OutsideBox = 0;

    for (const FFishSpawnPoint& P : Read.Points)
    {
        if (bOnlyPointsInsideBox && !IsInsideBox(P.Location, /*bIgnoreHeight=*/true))
        {
            ++OutsideBox;
            continue;
        }
        NewPoints.Add(P);
        PerHabitat.FindOrAdd(HabitatPoints::HabitatName(P.Habitat))++;
    }

    Modify();      // undo/redo, and marks the level as needing a save
    BakedPoints = MoveTemp(NewPoints);

    BakedSummary = FString::Printf(TEXT("%d points:"), BakedPoints.Num());
    for (const TPair<FString, int32>& Pair : PerHabitat)
    {
        BakedSummary += FString::Printf(TEXT(" %s=%d"), *Pair.Key, Pair.Value);
    }
    if (OutsideBox > 0) BakedSummary += FString::Printf(TEXT(" (%d outside box skipped)"), OutsideBox);
    if (Untagged > 0)   BakedSummary += FString::Printf(TEXT(" (%d points with no habitat tag skipped)"), Untagged);

    UE_LOG(LogFishSpawner, Log, TEXT("%s: baked from %s pin '%s' (%d data): %s"),
           *GetName(), *PCGSource->GetName(), *PCGOutputPin.ToString(), DataCount, *BakedSummary);

    if (DataCount == 0)
    {
        UE_LOG(LogFishSpawner, Warning,
               TEXT("%s: no point data on pin '%s'. Check that the PCG volume has been generated, that its graph's Output node ")
               TEXT("has a pin with exactly that name, and that the volume is not partitioned (Is Partitioned off)."),
               *GetName(), *PCGOutputPin.ToString());
    }
#endif
}

void AFishSpawner::ClearBakedPoints()
{
    Modify();
    BakedPoints.Empty();
    BakedSummary = TEXT("not baked");
}

// ---- Console commands: Fish.Respawn, Fish.Clear ----

namespace
{
    // The command may be handed the editor world; spawners only act in the Play world
    UWorld* FindPlayWorld(UWorld* Given)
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

    void ForEachSpawner(UWorld* Given, TFunctionRef<void(AFishSpawner&)> Fn, const TCHAR* CommandName)
    {
        UWorld* World = FindPlayWorld(Given);
        if (!World)
        {
            UE_LOG(LogFishSpawner, Warning, TEXT("%s: run it while playing (PIE)."), CommandName);
            return;
        }
        int32 Count = 0;
        for (TActorIterator<AFishSpawner> It(World); It; ++It)
        {
            Fn(**It);
            ++Count;
        }
        UE_LOG(LogFishSpawner, Log, TEXT("%s: ran on %d spawner(s)"), CommandName, Count);
    }
}

static FAutoConsoleCommandWithWorld GFishRespawnCommand(
    TEXT("Fish.Respawn"),
    TEXT("Every fish spawner clears its fish and spawns a fresh set"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        ForEachSpawner(World, [](AFishSpawner& S) { S.Respawn(); }, TEXT("Fish.Respawn"));
    }));

static FAutoConsoleCommandWithWorld GFishClearCommand(
    TEXT("Fish.Clear"),
    TEXT("Every fish spawner destroys the fish it spawned"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        ForEachSpawner(World, [](AFishSpawner& S) { S.ClearFish(); }, TEXT("Fish.Clear"));
    }));

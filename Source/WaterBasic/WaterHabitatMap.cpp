#include "WaterHabitatMap.h"
#include "WaterAtmosphereSettings.h"
#include "WaterAtmosphereSubsystem.h"
#include "WaterHabitatSettings.h"
#include "SwimDebug.h"
#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

DEFINE_LOG_CATEGORY_STATIC(LogWaterHabitatMap, Log, All);

namespace
{
    constexpr int32 H = HabitatPoints::NumHabitats;
}

// ---- FWaterHabitatMix ----

EFishHabitat FWaterHabitatMix::GetMain() const
{
    int32 Best = static_cast<int32>(EFishHabitat::Unknown);
    float BestShare = 0.f;
    for (int32 i = 0; i < H; ++i)
    {
        if (Shares[i] > BestShare) { BestShare = Shares[i]; Best = i; }
    }
    return static_cast<EFishHabitat>(Best);
}

FString FWaterHabitatMix::ToString() const
{
    if (Coverage <= 0.01f) return TEXT("open water (no habitat data)");

    FString Out;
    for (int32 i = 0; i < H; ++i)
    {
        if (Shares[i] >= 0.01f)
        {
            Out += FString::Printf(TEXT("%s %.0f%% "), *HabitatPoints::HabitatName(static_cast<EFishHabitat>(i)), Shares[i] * 100.f);
        }
    }
    Out += FString::Printf(TEXT("(cover %.0f%%)"), Coverage * 100.f);
    return Out;
}

// ---- AWaterHabitatMap ----

AWaterHabitatMap::AWaterHabitatMap()
{
#if UE_BUILD_SHIPPING
    PrimaryActorTick.bCanEverTick = false;
#else
    PrimaryActorTick.bCanEverTick = true;     // Swim.Debug drawing only
    PrimaryActorTick.TickInterval = 0.f;
#endif

    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AWaterHabitatMap::BeginPlay()
{
    Super::BeginPlay();

    if (UWaterAtmosphereSubsystem* Water = GetWorld() ? GetWorld()->GetSubsystem<UWaterAtmosphereSubsystem>() : nullptr)
    {
        Water->RegisterHabitatMap(this);
    }
    if (!HasData())
    {
        UE_LOG(LogWaterHabitatMap, Warning, TEXT("%s has no baked habitat grid; water fog will use the zone baseline only. ")
                                            TEXT("Press 'Bake Habitat From PCG'."), *GetName());
    }
}

void AWaterHabitatMap::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWaterAtmosphereSubsystem* Water = GetWorld() ? GetWorld()->GetSubsystem<UWaterAtmosphereSubsystem>() : nullptr)
    {
        Water->UnregisterHabitatMap(this);
    }
    Super::EndPlay(EndPlayReason);
}

// ---- Runtime lookup ----

void AWaterHabitatMap::Accumulate(int32 X, int32 Y, float Weight, FWaterHabitatMix& Out) const
{
    if (Weight <= 0.f || X < 0 || Y < 0 || X >= NumX || Y >= NumY) return;

    const uint8* Cell = &Cells[(Y * NumX + X) * H];
    const float Scale = Weight / 255.f;
    for (int32 i = 0; i < H; ++i)
    {
        Out.Shares[i] += Cell[i] * Scale;
    }
}

FWaterHabitatMix AWaterHabitatMap::SampleMix(const FVector& WorldPosition) const
{
    FWaterHabitatMix Mix;
    if (!HasData()) return Mix;

    // Bilinear between cell centres
    const float FX = (WorldPosition.X - GridOrigin.X) / GridCellCm - 0.5f;
    const float FY = (WorldPosition.Y - GridOrigin.Y) / GridCellCm - 0.5f;
    const int32 X0 = FMath::FloorToInt32(FX);
    const int32 Y0 = FMath::FloorToInt32(FY);
    const float TX = FX - X0;
    const float TY = FY - Y0;

    Accumulate(X0,     Y0,     (1.f - TX) * (1.f - TY), Mix);
    Accumulate(X0 + 1, Y0,     TX         * (1.f - TY), Mix);
    Accumulate(X0,     Y0 + 1, (1.f - TX) * TY,         Mix);
    Accumulate(X0 + 1, Y0 + 1, TX         * TY,         Mix);

    for (int32 i = 0; i < H; ++i)
    {
        Mix.Coverage += Mix.Shares[i];
    }
    Mix.Coverage = FMath::Min(Mix.Coverage, 1.f);
    return Mix;
}

// ---- Debug drawing ----

FColor AWaterHabitatMap::GetHabitatDebugColor(EFishHabitat Habitat)
{
    switch (Habitat)
    {
    case EFishHabitat::Coral:      return FColor(255, 105, 180);   // pink
    case EFishHabitat::MacroAlgae: return FColor(40, 170, 90);     // green
    case EFishHabitat::Turf:       return FColor(160, 200, 50);    // yellow-green
    case EFishHabitat::Sand:       return FColor(240, 220, 170);   // pale sand
    case EFishHabitat::Mud:        return FColor(130, 90, 45);     // brown
    case EFishHabitat::Artificial: return FColor(170, 170, 170);   // grey
    default:                       return FColor(60, 60, 150);     // dark blue
    }
}

void AWaterHabitatMap::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
#if !UE_BUILD_SHIPPING
    if (SwimDebug::IsEnabled())
    {
        DrawDebugCells();
    }
#endif
}

void AWaterHabitatMap::DrawDebugCells() const
{
    UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->PlayerCameraManager || !HasData()) return;

    // Flat squares 1.5 m under the head, so they read against any seabed depth
    const FVector Head = PC->PlayerCameraManager->GetCameraLocation();
    const float Z = Head.Z - 150.f;
    const int32 CX = FMath::FloorToInt32((Head.X - GridOrigin.X) / GridCellCm);
    const int32 CY = FMath::FloorToInt32((Head.Y - GridOrigin.Y) / GridCellCm);
    const int32 R = FMath::CeilToInt32(DebugDrawRadius * 100.f / GridCellCm);
    const FVector HalfSize(GridCellCm * 0.4f, GridCellCm * 0.4f, 2.f);

    for (int32 Y = FMath::Max(CY - R, 0); Y <= FMath::Min(CY + R, NumY - 1); ++Y)
    {
        for (int32 X = FMath::Max(CX - R, 0); X <= FMath::Min(CX + R, NumX - 1); ++X)
        {
            if (FMath::Square(X - CX) + FMath::Square(Y - CY) > R * R) continue;

            FWaterHabitatMix Mix;
            Accumulate(X, Y, 1.f, Mix);
            float Cover = 0.f;
            for (int32 i = 0; i < H; ++i) Cover += Mix.Shares[i];
            if (Cover < 0.05f) continue;    // unmapped: draw nothing

            const FVector Center(GridOrigin.X + (X + 0.5f) * GridCellCm, GridOrigin.Y + (Y + 0.5f) * GridCellCm, Z);
            // Thicker line = better mapped
            DrawDebugBox(World, Center, HalfSize, GetHabitatDebugColor(Mix.GetMain()), false, -1.f, 0,
                         Cover > 0.66f ? 6.f : (Cover > 0.33f ? 3.f : 1.f));
        }
    }

    const FWaterHabitatMix Here = SampleMix(Head);
    SwimDebug::Screen(SwimDebug::MsgKey::Habitat, GetHabitatDebugColor(Here.GetMain()),
                      FString::Printf(TEXT("Habitat: %s"), *Here.ToString()));
}

// ---- Baking (editor only) ----

void AWaterHabitatMap::BakeHabitatFromPCG()
{
#if WITH_EDITOR
    FHabitatPointRead Read;
    if (!HabitatPoints::ReadFromPCG(PCGSource, PCGOutputPin, Read))
    {
        BakedSummary = Read.Error;
        UE_LOG(LogWaterHabitatMap, Warning, TEXT("%s: %s"), *GetName(), *BakedSummary);
        return;
    }
    if (Read.Points.Num() == 0)
    {
        BakedSummary = FString::Printf(TEXT("Bake failed: no habitat points on pin '%s' (%d data, %d untagged). ")
                                       TEXT("Generate the PCG volume first; it must not be partitioned."),
                                       *PCGOutputPin.ToString(), Read.DataCount, Read.Untagged);
        UE_LOG(LogWaterHabitatMap, Warning, TEXT("%s: %s"), *GetName(), *BakedSummary);
        return;
    }

    const UWaterHabitatSettings* HabitatSettings = UWaterAtmosphereSettings::GetHabitatSettings();
    const float CellCm = CellSize * 100.f;
    const float RadiusCm = HabitatSettings->SampleRadius * 100.f;

    // Grid bounds: every point, padded by the sample radius so the soft edge fits
    FBox2D Bounds(ForceInit);
    for (const FFishSpawnPoint& P : Read.Points)
    {
        Bounds += FVector2D(P.Location.X, P.Location.Y);
    }
    Bounds = Bounds.ExpandBy(RadiusCm + CellCm * (EdgeSoftenCells + 1.f));

    const int32 NewNumX = FMath::Max(1, FMath::CeilToInt32(Bounds.GetSize().X / CellCm));
    const int32 NewNumY = FMath::Max(1, FMath::CeilToInt32(Bounds.GetSize().Y / CellCm));
    if (int64(NewNumX) * NewNumY > 4'000'000)
    {
        BakedSummary = FString::Printf(TEXT("Bake failed: %d x %d cells is too many. Raise Cell Size."), NewNumX, NewNumY);
        UE_LOG(LogWaterHabitatMap, Warning, TEXT("%s: %s"), *GetName(), *BakedSummary);
        return;
    }
    const int32 NumCells = NewNumX * NewNumY;

    // 1) Raw point counts per cell per habitat
    TArray<float> Raw;
    Raw.SetNumZeroed(NumCells * H);
    TArray<int32> PerHabitatPoints;
    PerHabitatPoints.SetNumZeroed(H);
    for (const FFishSpawnPoint& P : Read.Points)
    {
        const int32 X = FMath::Clamp(FMath::FloorToInt32((P.Location.X - Bounds.Min.X) / CellCm), 0, NewNumX - 1);
        const int32 Y = FMath::Clamp(FMath::FloorToInt32((P.Location.Y - Bounds.Min.Y) / CellCm), 0, NewNumY - 1);
        const int32 Hab = FMath::Clamp(static_cast<int32>(P.Habitat), 0, H - 1);
        Raw[(Y * NewNumX + X) * H + Hab] += 1.f;
        ++PerHabitatPoints[Hab];
    }

    // Per cell: its habitat proportions (normalised), and whether it holds any points
    TArray<float> Norm;
    Norm.SetNumZeroed(NumCells * H);
    TArray<uint8> Occupied;
    Occupied.SetNumZeroed(NumCells);
    for (int32 c = 0; c < NumCells; ++c)
    {
        float Total = 0.f;
        for (int32 i = 0; i < H; ++i) Total += Raw[c * H + i];
        if (Total <= 0.f) continue;
        Occupied[c] = 1;
        for (int32 i = 0; i < H; ++i) Norm[c * H + i] = Raw[c * H + i] / Total;
    }

    // 2) Soft-edged disc kernel: weight 1 inside the radius, fading to 0 across EdgeSoftenCells
    struct FTap { int32 DX; int32 DY; float W; };
    TArray<FTap> Kernel;
    const float RadiusCells = RadiusCm / CellCm;
    const float Soft = FMath::Max(EdgeSoftenCells, 0.01f);
    const int32 Reach = FMath::CeilToInt32(RadiusCells + Soft * 0.5f);
    for (int32 DY = -Reach; DY <= Reach; ++DY)
    {
        for (int32 DX = -Reach; DX <= Reach; ++DX)
        {
            const float Dist = FMath::Sqrt(float(DX * DX + DY * DY));
            const float W = FMath::Clamp((RadiusCells - Dist) / Soft + 0.5f, 0.f, 1.f);
            if (W > 0.f) Kernel.Add({ DX, DY, W });
        }
    }

    // 3) Blur into the final bytes (rows in parallel; this is editor time only)
    TArray<uint8> NewCells;
    NewCells.SetNumZeroed(NumCells * H);
    TArray<float> RowCoverage;
    RowCoverage.SetNumZeroed(NewNumY);
    const float FullCover = FMath::Max(FullCoverageFraction, 0.01f);

    ParallelFor(NewNumY, [&](int32 Y)
    {
        float RowCoverSum = 0.f;
        for (int32 X = 0; X < NewNumX; ++X)
        {
            float SumW = 0.f;
            float OccW = 0.f;
            float Mix[H] = {};
            for (const FTap& T : Kernel)
            {
                SumW += T.W;   // taps off the grid count as unmapped
                const int32 NX = X + T.DX;
                const int32 NY = Y + T.DY;
                if (NX < 0 || NY < 0 || NX >= NewNumX || NY >= NewNumY) continue;
                const int32 N = NY * NewNumX + NX;
                if (!Occupied[N]) continue;
                OccW += T.W;
                for (int32 i = 0; i < H; ++i) Mix[i] += T.W * Norm[N * H + i];
            }
            if (OccW <= 0.f) continue;

            const float Coverage = FMath::Clamp((OccW / SumW) / FullCover, 0.f, 1.f);
            RowCoverSum += Coverage;
            uint8* Out = &NewCells[(Y * NewNumX + X) * H];
            for (int32 i = 0; i < H; ++i)
            {
                Out[i] = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(Mix[i] / OccW * Coverage * 255.f), 0, 255));
            }
        }
        RowCoverage[Y] = RowCoverSum;
    });

    Modify();      // undo/redo, and marks the level as needing a save
    GridOrigin = Bounds.Min;
    GridCellCm = CellCm;
    NumX = NewNumX;
    NumY = NewNumY;
    Cells = MoveTemp(NewCells);

    float TotalCover = 0.f;
    for (float C : RowCoverage) TotalCover += C;

    BakedSummary = FString::Printf(TEXT("%d x %d cells (%.0f x %.0f m, %.0f KB), %d points:"),
                                   NumX, NumY, NumX * CellSize, NumY * CellSize, Cells.Num() / 1024.f, Read.Points.Num());
    for (int32 i = 0; i < H; ++i)
    {
        if (PerHabitatPoints[i] > 0)
        {
            BakedSummary += FString::Printf(TEXT(" %s=%d"), *HabitatPoints::HabitatName(static_cast<EFishHabitat>(i)), PerHabitatPoints[i]);
        }
    }
    BakedSummary += FString::Printf(TEXT("; mapped area ~%.0f%% of grid; radius %.0f m"),
                                    100.f * TotalCover / float(NumCells), HabitatSettings->SampleRadius);
    if (Read.Untagged > 0) BakedSummary += FString::Printf(TEXT(" (%d untagged points skipped)"), Read.Untagged);

    UE_LOG(LogWaterHabitatMap, Log, TEXT("%s: baked from %s pin '%s': %s"),
           *GetName(), *PCGSource->GetName(), *PCGOutputPin.ToString(), *BakedSummary);
#endif
}

void AWaterHabitatMap::ClearHabitat()
{
    Modify();
    Cells.Empty();
    NumX = NumY = 0;
    BakedSummary = TEXT("not baked");
}

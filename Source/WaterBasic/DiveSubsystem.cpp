#include "DiveSubsystem.h"
#include "PhotoJournalSubsystem.h"
#include "PhotoCameraComponent.h"
#include "SwimMovementComponent.h"
#include "ZoneSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogDive, Log, All);

bool UDiveSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UDiveSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UDiveSubsystem, STATGROUP_Tickables);
}

void UDiveSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);

    // The journal lives on the game instance, which outlives this world: unbind in Deinitialize
    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(&InWorld))
    {
        Journal = J;
        J->OnPhotoRecorded.AddDynamic(this, &UDiveSubsystem::HandlePhotoRecorded);
    }
    UE_LOG(LogDive, Log, TEXT("Dive loop ready: swim under water to start a dive, stay at the surface %.0f s to end it"),
           SurfaceToEndSeconds);
}

void UDiveSubsystem::Deinitialize()
{
    if (UPhotoJournalSubsystem* J = Journal.Get())
    {
        J->OnPhotoRecorded.RemoveDynamic(this, &UDiveSubsystem::HandlePhotoRecorded);
    }
    Super::Deinitialize();
}

bool UDiveSubsystem::QueryPlayer(bool& bOutInWater, float& OutDepthCm)
{
    bOutInWater = false;
    OutDepthCm = 0.f;

    const UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn) return false;

    // Any pawn with a swim component works, not just AVRSwimPawn
    USwimMovementComponent* Swim = CachedSwim.Get();
    if (!Swim || Swim->GetOwner() != Pawn)
    {
        Swim = Pawn->FindComponentByClass<USwimMovementComponent>();
        CachedSwim = Swim;
    }
    if (!Swim) return false;
    bOutInWater = Swim->IsInWater();

    // Depth at the eyes, the same answer the depth meter and fish get
    if (PC->PlayerCameraManager)
    {
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            FWaterSample Water;
            if (Zones->QueryWater(PC->PlayerCameraManager->GetCameraLocation(), Water))
            {
                OutDepthCm = FMath::Max(0.f, Water.DepthCm);
            }
        }
    }
    return true;
}

void UDiveSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    bool bInWater = false;
    if (!QueryPlayer(bInWater, DepthCm)) return;

    switch (State)
    {
    case EDiveState::Ready:
        if (bInWater) StartDive();
        break;

    case EDiveState::Diving:
        MaxDepthCm = FMath::Max(MaxDepthCm, DepthCm);
        if (!bInWater)
        {
            SurfaceTimer = SurfaceToEndSeconds;
            SetState(EDiveState::Surfacing);
        }
        break;

    case EDiveState::Surfacing:
        if (bInWater)
        {
            SetState(EDiveState::Diving);       // went back down: same dive carries on
        }
        else
        {
            SurfaceTimer -= DeltaTime;
            if (SurfaceTimer <= 0.f) EndDive();
        }
        break;
    }
}

void UDiveSubsystem::SetState(EDiveState NewState)
{
    if (State == NewState) return;
    State = NewState;
    OnDiveStateChanged.Broadcast(State);
}

float UDiveSubsystem::GetDiveSeconds() const
{
    const UWorld* World = GetWorld();
    if (!World || DiveNumber == 0) return 0.f;
    const double End = (State == EDiveState::Ready) ? DiveEndTime : World->GetTimeSeconds();
    return static_cast<float>(End - DiveStartTime);
}

int32 UDiveSubsystem::GetDiveScore() const
{
    const UPhotoJournalSubsystem* J = Journal.Get();
    return J ? J->GetDiveScore() : 0;
}

void UDiveSubsystem::StartDive()
{
    UWorld* World = GetWorld();
    ++DiveNumber;
    DiveStartTime = World ? World->GetTimeSeconds() : 0.0;
    MaxDepthCm = DepthCm;
    DivePhotos = 0;
    DiveSpecies.Reset();
    DiveNewSpecies.Reset();
    DiveBestSpecies = nullptr;
    DiveBestPoints = 0;

    if (UPhotoJournalSubsystem* J = Journal.Get()) J->ResetDive();

    // Fresh roll of film for every dive
    for (TObjectIterator<UPhotoCameraComponent> It; It; ++It)
    {
        if (It->GetWorld() == World) It->ReloadFilm();
    }

    UE_LOG(LogDive, Log, TEXT("Dive %d started"), DiveNumber);
    SetState(EDiveState::Diving);
}

void UDiveSubsystem::EndDive()
{
    if (State == EDiveState::Ready) return;
    const UWorld* World = GetWorld();
    DiveEndTime = World ? World->GetTimeSeconds() : DiveStartTime;
    const float Duration = static_cast<float>(DiveEndTime - DiveStartTime);

    // A quick dip with nothing photographed isn't worth a results screen
    if (Duration < MinDiveSeconds && DivePhotos == 0)
    {
        UE_LOG(LogDive, Log, TEXT("Dive %d was a %.0f s dip with no photos; not reported"), DiveNumber, Duration);
        --DiveNumber;
        SetState(EDiveState::Ready);
        return;
    }

    FDiveSummary Summary;
    Summary.DiveNumber = DiveNumber;
    Summary.Score = GetDiveScore();
    Summary.Photos = DivePhotos;
    Summary.DurationSeconds = Duration;
    Summary.MaxDepthCm = MaxDepthCm;
    Summary.NewSpecies = DiveNewSpecies;
    Summary.SpeciesPhotographed = DiveSpecies;
    Summary.BestShotSpecies = DiveBestSpecies;
    Summary.BestShotPoints = DiveBestPoints;
    LastDive = Summary;
    bHasLastDive = true;

    UE_LOG(LogDive, Log, TEXT("Dive %d over: %d points, %d photos, %d new species, %.0f s, max %.1f m"),
           DiveNumber, Summary.Score, Summary.Photos, Summary.NewSpecies.Num(), Duration, MaxDepthCm / 100.f);

    SetState(EDiveState::Ready);
    OnDiveEnded.Broadcast(Summary);
}

void UDiveSubsystem::EndDiveNow()
{
    EndDive();
}

void UDiveSubsystem::HandlePhotoRecorded(const FPhotoResult& Result)
{
    if (State == EDiveState::Ready || !Result.Species) return;    // only photos taken during a dive count here

    ++DivePhotos;
    DiveSpecies.AddUnique(Result.Species);
    if (Result.bNewSpecies) DiveNewSpecies.AddUnique(Result.Species);
    if (Result.Points > DiveBestPoints)
    {
        DiveBestPoints = Result.Points;
        DiveBestSpecies = Result.Species;
    }
}

void UDiveSubsystem::LogStatus() const
{
    static const TCHAR* StateNames[] = { TEXT("Ready"), TEXT("Diving"), TEXT("Surfacing") };
    const FString Line = FString::Printf(TEXT("Dive.Status: %s | dive %d | %.0f s | depth %.1f m (max %.1f) | %d pts, %d photos%s"),
        StateNames[static_cast<int32>(State)], DiveNumber, GetDiveSeconds(), DepthCm / 100.f, MaxDepthCm / 100.f,
        GetDiveScore(), DivePhotos,
        State == EDiveState::Surfacing ? *FString::Printf(TEXT(" | ending in %.1f s"), SurfaceTimer) : TEXT(""));
    UE_LOG(LogDive, Log, TEXT("%s"), *Line);
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 6.f, FColor::Cyan, Line);
}

// ---- Console commands: Dive.Status, Dive.End ----
namespace
{
    UDiveSubsystem* FindDive(UWorld* Given)
    {
        if (Given && (Given->WorldType == EWorldType::PIE || Given->WorldType == EWorldType::Game))
        {
            if (UDiveSubsystem* D = Given->GetSubsystem<UDiveSubsystem>()) return D;
        }
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* W = Context.World();
                if (W && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game))
                {
                    if (UDiveSubsystem* D = W->GetSubsystem<UDiveSubsystem>()) return D;
                }
            }
        }
        UE_LOG(LogDive, Warning, TEXT("No dive loop: run it while playing (PIE)."));
        return nullptr;
    }
}

static FAutoConsoleCommandWithWorld GDiveStatusCommand(
    TEXT("Dive.Status"), TEXT("Current dive state, time, depth and score"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (const UDiveSubsystem* D = FindDive(World)) D->LogStatus();
    }));

static FAutoConsoleCommandWithWorld GDiveEndCommand(
    TEXT("Dive.End"), TEXT("Ends the current dive now and shows its results"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (UDiveSubsystem* D = FindDive(World)) { D->EndDiveNow(); D->LogStatus(); }
    }));

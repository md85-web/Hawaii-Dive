#include "FishRegistrySubsystem.h"
#include "FishBase.h"
#include "FishSpeciesData.h"
#include "HAL/IConsoleManager.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/Engine.h"

DEFINE_LOG_CATEGORY_STATIC(LogFishRegistry, Log, All);

bool UFishRegistrySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UFishRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Fish.Empty();
    UE_LOG(LogFishRegistry, Log, TEXT("Initialize"));
}

void UFishRegistrySubsystem::Deinitialize()
{
    UE_LOG(LogFishRegistry, Log, TEXT("Deinitialize (%d fish entries dropped)"), Fish.Num());
    Fish.Empty();
    Super::Deinitialize();
}

TStatId UFishRegistrySubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UFishRegistrySubsystem, STATGROUP_Tickables);
}

void UFishRegistrySubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    const UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->PlayerCameraManager || DeltaTime <= 0.f)
    {
        bHasPlayerView = false;
        return;
    }

    const FVector NewLocation = PC->PlayerCameraManager->GetCameraLocation();
    if (!bHasPlayerView || DeltaTime > 0.25f)
    {
        // First frame, or a hitch: no trustworthy velocity yet
        PlayerViewVelocity = FVector::ZeroVector;
    }
    else
    {
        // Raw per-frame headset velocity is jittery (tracking noise). Smooth it with a ~0.15 s
        // exponential filter: frame-rate independent, same idea as the drag in Part 1.
        const FVector Raw = (NewLocation - PlayerViewLocation) / DeltaTime;
        const float Alpha = 1.f - FMath::Exp(-DeltaTime / 0.15f);
        PlayerViewVelocity = FMath::Lerp(PlayerViewVelocity, Raw, Alpha);
    }
    PlayerViewLocation = NewLocation;
    bHasPlayerView = true;
}

void UFishRegistrySubsystem::RegisterFish(AFishBase* InFish)
{
    if (!InFish) return;
    Fish.AddUnique(InFish);
    UE_LOG(LogFishRegistry, Log, TEXT("Registered %s (%s, %d total)"),
           *InFish->GetName(), *InFish->GetSpeciesLabel(), Fish.Num());
}

void UFishRegistrySubsystem::UnregisterFish(AFishBase* InFish)
{
    if (!InFish) return;
    Fish.Remove(InFish);
    // Also sweep out any entries that have already gone stale
    Fish.RemoveAll([](const TWeakObjectPtr<AFishBase>& W) { return !W.IsValid(); });
    UE_LOG(LogFishRegistry, Log, TEXT("Unregistered %s (%d total)"), *InFish->GetName(), Fish.Num());
}

void UFishRegistrySubsystem::GetFishNear(const FVector& Location, float Radius, TArray<AFishBase*>& OutFish) const
{
    OutFish.Reset();
    const float RadiusSq = Radius * Radius;   // compare squared distances: no square root per fish

    for (const TWeakObjectPtr<AFishBase>& Weak : Fish)
    {
        AFishBase* F = Weak.Get();
        if (F && FVector::DistSquared(F->GetActorLocation(), Location) <= RadiusSq)
        {
            OutFish.Add(F);
        }
    }
}

void UFishRegistrySubsystem::GetAllFish(TArray<AFishBase*>& OutFish) const
{
    OutFish.Reset();
    for (const TWeakObjectPtr<AFishBase>& Weak : Fish)
    {
        if (AFishBase* F = Weak.Get()) OutFish.Add(F);
    }
}

void UFishRegistrySubsystem::GetFishBySpecies(const UFishSpeciesData* Species, TArray<AFishBase*>& OutFish) const
{
    OutFish.Reset();
    if (!Species) return;

    for (const TWeakObjectPtr<AFishBase>& Weak : Fish)
    {
        AFishBase* F = Weak.Get();
        if (F && F->GetSpecies() == Species)
        {
            OutFish.Add(F);
        }
    }
}

int32 UFishRegistrySubsystem::GetFishCount() const
{
    int32 Count = 0;
    for (const TWeakObjectPtr<AFishBase>& Weak : Fish)
    {
        if (Weak.IsValid()) ++Count;
    }
    return Count;
}

void UFishRegistrySubsystem::LogFish() const
{
    TMap<FString, int32> PerSpecies;
    int32 Stale = 0;

    for (const TWeakObjectPtr<AFishBase>& Weak : Fish)
    {
        if (const AFishBase* F = Weak.Get())
        {
            PerSpecies.FindOrAdd(F->GetSpeciesLabel())++;
        }
        else
        {
            ++Stale;
        }
    }

    // Built as lines so the same text goes to the Output Log and the screen
    TArray<FString> Lines;
    Lines.Add(FString::Printf(TEXT("---- Fish.List: %d registered fish entries ----"), Fish.Num()));
    for (const TPair<FString, int32>& Pair : PerSpecies)
    {
        Lines.Add(FString::Printf(TEXT("  %s: %d"), *Pair.Key, Pair.Value));
    }
    Lines.Add(FString::Printf(TEXT("---- stale entries: %d ----"), Stale));

    for (const FString& Line : Lines)
    {
        UE_LOG(LogFishRegistry, Log, TEXT("%s"), *Line);
    }

    // A console command's answer is always shown, like the swim test pulse
    if (GEngine)
    {
        // On-screen messages stack newest-on-top, so add them in reverse
        for (int32 i = Lines.Num() - 1; i >= 0; --i)
        {
            GEngine->AddOnScreenDebugMessage(-1, 8.f, Stale > 0 ? FColor::Red : FColor::Cyan, Lines[i]);
        }
    }
}

// ---- Console command: Fish.List ----
static FAutoConsoleCommandWithWorld GFishListCommand(
    TEXT("Fish.List"),
    TEXT("Lists live fish counts per species (and any stale registry entries) in the Output Log and on screen"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        // Typed in the editor's Output Log, the command can receive the editor world rather than
        // the Play world. The registry only exists in Play worlds, so fall back to the running one.
        const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
        if (!Registry && GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* W = Context.World();
                if (W && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game))
                {
                    Registry = W->GetSubsystem<UFishRegistrySubsystem>();
                    if (Registry) break;
                }
            }
        }

        if (Registry)
        {
            Registry->LogFish();
        }
        else
        {
            const FString Msg = TEXT("Fish.List: no fish registry found. Run it while playing (PIE). ")
                                TEXT("If you are playing, restart the editor after building.");
            UE_LOG(LogFishRegistry, Warning, TEXT("%s"), *Msg);
            if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Red, Msg);
        }
    }));

void UFishRegistrySubsystem::ReportThreat(const FString& FishName)
{
    if (const UWorld* World = GetWorld()) ThreatTime = World->GetTimeSeconds();
    ThreatName = FishName;
}

bool UFishRegistrySubsystem::HasRecentThreat(float WithinSeconds) const
{
    const UWorld* World = GetWorld();
    return World && (World->GetTimeSeconds() - ThreatTime) < WithinSeconds;
}

#include "DiveTravel.h"
#include "DiveSiteBoard.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDiveTravel, Log, All);

UDiveTravelSettings::UDiveTravelSettings()
{
    HubLevel = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Levels/Hub/L_Hub_MokuOla.L_Hub_MokuOla")));
}

namespace
{
    // The world a trip is leaving. Cleared by itself when that world goes away (weak pointer).
    TWeakObjectPtr<UWorld> GTravelingFrom;

    // The cave game has its own hub, so it never passes through the museum one
    TSoftObjectPtr<UWorld> HubFor(const UWorld* World)
    {
        if (World && World->GetMapName().Contains(TEXT("Cave")))
        {
            return TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Levels/Cave/L_CaveHub_MokuOla.L_CaveHub_MokuOla")));
        }
        return GetDefault<UDiveTravelSettings>()->HubLevel;
    }
}

bool UDiveTravelLibrary::TravelToLevel(const UObject* WorldContext, TSoftObjectPtr<UWorld> Level)
{
    UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
    if (!World || Level.IsNull())
    {
        UE_LOG(LogDiveTravel, Warning, TEXT("TravelToLevel: no world or no level"));
        return false;
    }
    if (GTravelingFrom.Get() == World)
    {
        return false;   // already on the way somewhere
    }
    GTravelingFrom = World;

    const FName Package(*Level.ToSoftObjectPath().GetLongPackageName());
    const float Fade = GetDefault<UDiveTravelSettings>()->FadeSeconds;
    UE_LOG(LogDiveTravel, Log, TEXT("Travelling to %s"), *Package.ToString());

    APlayerController* PC = World->GetFirstPlayerController();
    if (Fade <= 0.f || !PC || !PC->PlayerCameraManager)
    {
        UGameplayStatics::OpenLevel(World, Package);
        return true;
    }

    // Fade out and stay black; the new level starts unfaded
    PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, Fade, FLinearColor::Black, false, true);
    FTimerHandle Handle;
    World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(World, [World, Package]()
    {
        UGameplayStatics::OpenLevel(World, Package);
    }), Fade, false);
    return true;
}

bool UDiveTravelLibrary::ReturnToHub(const UObject* WorldContext)
{
    const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
    return TravelToLevel(WorldContext, HubFor(World));
}

void UDiveTravelLibrary::QuitGame(const UObject* WorldContext)
{
    UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
    if (!World) return;
    UE_LOG(LogDiveTravel, Log, TEXT("Quitting"));
    UKismetSystemLibrary::QuitGame(World, World->GetFirstPlayerController(), EQuitPreference::Quit, false);
}

bool UDiveTravelLibrary::IsInHub(const UObject* WorldContext)
{
    const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
    const TSoftObjectPtr<UWorld> Hub = HubFor(World);
    if (!World || Hub.IsNull()) return false;

    // In PIE the package is called UEDPIE_0_<name>: compare without that prefix
    const FString Current = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());
    return Current == Hub.ToSoftObjectPath().GetLongPackageName();
}

bool UDiveTravelLibrary::IsTraveling(const UObject* WorldContext)
{
    const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
    return World && GTravelingFrom.Get() == World;
}

// ---- Console: Dive.Go, Dive.Quit (for testing without the headset) ----
namespace
{
    UWorld* FindGameWorld(UWorld* Given)
    {
        if (Given && (Given->WorldType == EWorldType::PIE || Given->WorldType == EWorldType::Game)) return Given;
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* W = Context.World();
                if (W && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)) return W;
            }
        }
        UE_LOG(LogDiveTravel, Warning, TEXT("Not playing: run this in PIE or the game."));
        return nullptr;
    }
}

static FAutoConsoleCommandWithWorldAndArgs GDiveGoCommand(
    TEXT("Dive.Go"),
    TEXT("Dive.Go A|B|C|D (a site on the hub's board), Dive.Go Hub, or Dive.Go /Game/Path/To/Level"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* Given)
    {
        UWorld* World = FindGameWorld(Given);
        if (!World) return;
        const FString Target = Args.Num() > 0 ? Args[0] : FString(TEXT("Hub"));

        if (Target.Equals(TEXT("Hub"), ESearchCase::IgnoreCase))
        {
            UDiveTravelLibrary::ReturnToHub(World);
            return;
        }
        if (Target.StartsWith(TEXT("/")))
        {
            FString Path = Target;
            if (!Path.Contains(TEXT("."))) Path += TEXT(".") + FPackageName::GetShortName(Path);
            UDiveTravelLibrary::TravelToLevel(World, TSoftObjectPtr<UWorld>(FSoftObjectPath(Path)));
            return;
        }
        for (TActorIterator<ADiveSiteBoard> It(World); It; ++It)
        {
            const int32 Index = It->FindSiteIndex(Target);
            if (Index != INDEX_NONE)
            {
                It->DiveTo(Index);
                return;
            }
        }
        UE_LOG(LogDiveTravel, Warning, TEXT("Dive.Go %s: no dive site board in this level has that site (try Dive.Go Hub first)"), *Target);
    }));

static FAutoConsoleCommandWithWorld GDiveQuitCommand(
    TEXT("Dive.Quit"), TEXT("Quits the game (stops PIE)"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* Given)
    {
        if (UWorld* World = FindGameWorld(Given)) UDiveTravelLibrary::QuitGame(World);
    }));

#include "ZoneSubsystem.h"
#include "ZoneActor.h"
#include "SwimDebug.h"
#include "Engine/Engine.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogZoneSubsystem, Log, All);

bool UZoneSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UZoneSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Zones.Empty();
    UE_LOG(LogZoneSubsystem, Log, TEXT("Initialize"));
}

void UZoneSubsystem::Deinitialize()
{
    UE_LOG(LogZoneSubsystem, Log, TEXT("Deinitialize (%d zone entries dropped)"), Zones.Num());
    Zones.Empty();
    Super::Deinitialize();
}

TStatId UZoneSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UZoneSubsystem, STATGROUP_Tickables);
}

void UZoneSubsystem::RegisterZone(AZoneActor* Zone)
{
    if (!Zone) return;
    Zones.AddUnique(Zone);
    UE_LOG(LogZoneSubsystem, Log, TEXT("Registered %s (%d total)"), *GetNameSafe(Zone), Zones.Num());
}

void UZoneSubsystem::UnregisterZone(AZoneActor* Zone)
{
    if (!Zone) return;
    Zones.Remove(Zone);
    // Also sweep out any entries that have already gone stale
    Zones.RemoveAll([](const TWeakObjectPtr<AZoneActor>& W) { return !W.IsValid(); });
    UE_LOG(LogZoneSubsystem, Log, TEXT("Unregistered %s (%d total)"), *GetNameSafe(Zone), Zones.Num());
}

AZoneActor* UZoneSubsystem::FindZoneAt(const FVector& WorldPosition, bool bIgnoreHeight) const
{
    AZoneActor* Best = nullptr;

    for (const TWeakObjectPtr<AZoneActor>& Weak : Zones)
    {
        AZoneActor* Zone = Weak.Get();
        if (!Zone || !Zone->ContainsPoint(WorldPosition, bIgnoreHeight)) continue;

        const bool bHigherPriority = !Best || Zone->Priority > Best->Priority;
        const bool bTieSmaller = Best && Zone->Priority == Best->Priority
                                      && Zone->GetVolume() < Best->GetVolume();
        if (bHigherPriority || bTieSmaller)
        {
            Best = Zone;
        }
    }
    return Best;
}

bool UZoneSubsystem::QueryWater(const FVector& WorldPosition, FWaterSample& Out) const
{
    Out = FWaterSample();

    AZoneActor* Zone = FindZoneAt(WorldPosition, /*bIgnoreHeight=*/true);
    if (!Zone) return false;

    Out.Zone = Zone;
    Out.SurfaceZ = Zone->GetSurfaceZ();
    Out.DepthCm = Out.SurfaceZ - WorldPosition.Z;      // depth = surface - Z
    Out.DragCoefficient = Zone->GetDragCoefficient();
    return true;
}

void UZoneSubsystem::LogZones() const
{
    int32 Stale = 0;
    UE_LOG(LogZoneSubsystem, Log, TEXT("---- %d registered zone entries ----"), Zones.Num());

    for (const TWeakObjectPtr<AZoneActor>& Weak : Zones)
    {
        if (const AZoneActor* Zone = Weak.Get())
        {
            UE_LOG(LogZoneSubsystem, Log, TEXT("  %s  name=%s  priority=%d  location=%s"),
                   *Zone->GetName(), *Zone->GetZoneName().ToString(), Zone->Priority,
                   *Zone->GetActorLocation().ToString());
        }
        else
        {
            ++Stale;
            UE_LOG(LogZoneSubsystem, Warning, TEXT("  <STALE entry>"));
        }
    }
    UE_LOG(LogZoneSubsystem, Log, TEXT("---- stale entries: %d ----"), Stale);
}

void UZoneSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (!SwimDebug::IsEnabled()) return;

    const UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    if (!PC) return;

    FVector Position;
    if (const APawn* Pawn = PC->GetPawn())
    {
        Position = Pawn->GetActorLocation();
    }
    else if (PC->PlayerCameraManager)
    {
        Position = PC->PlayerCameraManager->GetCameraLocation();
    }
    else
    {
        return;
    }

    FWaterSample Water;
    const AZoneActor* Zone = QueryWater(Position, Water) ? Water.Zone : nullptr;
    SwimDebug::Screen(SwimDebug::MsgKey::Zone, Zone ? FColor::Green : FColor::Silver,
        FString::Printf(TEXT("Zone: %s"), Zone ? *Zone->GetZoneName().ToString() : TEXT("none")));
}

// ---- Console command: Zone.List ----
static FAutoConsoleCommandWithWorld GZoneListCommand(
    TEXT("Zone.List"),
    TEXT("Lists all currently registered zones in the Output Log"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (World)
        {
            if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
            {
                Zones->LogZones();
            }
        }
    }));

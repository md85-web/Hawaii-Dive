#include "ZoneActor.h"
#include "ZoneSettings.h"
#include "ZoneSubsystem.h"
#include "SwimDebug.h"
#include "Components/BoxComponent.h"
#include "DrawDebugHelpers.h"

AZoneActor::AZoneActor()
{
    PrimaryActorTick.bCanEverTick = true;

    Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
    SetRootComponent(Box);
    Box->SetBoxExtent(FVector(200.f, 200.f, 200.f));
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

FName AZoneActor::GetZoneName() const
{
    return Settings ? Settings->ZoneName : ZoneName;
}

FColor AZoneActor::GetZoneColor() const
{
    return Settings ? Settings->DebugColor.ToFColor(true) : DebugColor;
}

float AZoneActor::GetDragCoefficient() const
{
    return Settings ? Settings->DragCoefficient : DragCoefficient;
}

bool AZoneActor::ContainsPoint(const FVector& WorldPosition, bool bIgnoreHeight) const
{
    const FVector Local = Box->GetComponentTransform().InverseTransformPosition(WorldPosition);
    const FVector Extent = Box->GetUnscaledBoxExtent();
    return FMath::Abs(Local.X) <= Extent.X
        && FMath::Abs(Local.Y) <= Extent.Y
        && (bIgnoreHeight || FMath::Abs(Local.Z) <= Extent.Z);
}

float AZoneActor::GetSurfaceZ() const
{
    return Box->GetComponentLocation().Z + Box->GetScaledBoxExtent().Z;
}

float AZoneActor::GetVolume() const
{
    const FVector E = Box->GetScaledBoxExtent() * 2.f;
    return E.X * E.Y * E.Z;
}

void AZoneActor::BeginPlay()
{
    Super::BeginPlay();

    if (UWorld* World = GetWorld())
    {
        if (UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            Zones->RegisterZone(this);
        }
    }
}

void AZoneActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld())
    {
        if (UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            Zones->UnregisterZone(this);
        }
    }

    Super::EndPlay(EndPlayReason);
}

void AZoneActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (!SwimDebug::IsEnabled()) return;

    // Read every frame, so changing Settings (or editing the asset) shows up immediately
    const FColor Color = GetZoneColor();

    DrawDebugBox(GetWorld(), Box->GetComponentLocation(), Box->GetScaledBoxExtent(),
                 Box->GetComponentQuat(), Color, false, -1.f, 0, LineThickness);

    DrawDebugString(GetWorld(), Box->GetComponentLocation() + FVector(0.f, 0.f, Box->GetScaledBoxExtent().Z),
                    FString::Printf(TEXT("%s (P%d, drag %.2f)"),
                                    *GetZoneName().ToString(), Priority, GetDragCoefficient()),
                    nullptr, Color, 0.f, true);
}

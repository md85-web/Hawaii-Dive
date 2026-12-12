#include "ZoneActor.h"
#include "ZoneSettings.h"
#include "ZoneSubsystem.h"
#include "SwimDebug.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "DrawDebugHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogZoneActor, Log, All);

namespace
{
    // /Engine/BasicShapes/Plane is 100 x 100 cm, centred, facing +Z
    constexpr float PlaneMeshSize = 100.f;
}

AZoneActor::AZoneActor()
{
    PrimaryActorTick.bCanEverTick = true;

    Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
    SetRootComponent(Box);
    Box->SetBoxExtent(FVector(200.f, 200.f, 200.f));
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Surface"));
    Surface->SetupAttachment(Box);
    Surface->SetMobility(EComponentMobility::Movable);              // same as the box, so it can follow it
    Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // swimming, fish traces and PCG ignore it
    Surface->SetCanEverAffectNavigation(false);
    Surface->SetCastShadow(false);
    Surface->bReceivesDecals = false;
    Surface->SetGenerateOverlapEvents(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
    if (PlaneMesh.Succeeded())
    {
        Surface->SetStaticMesh(PlaneMesh.Object);
    }
}

UMaterialInterface* AZoneActor::GetSurfaceMaterial() const
{
    if (SurfaceMaterialOverride) return SurfaceMaterialOverride;
    return Settings ? Settings->SurfaceMaterial.Get() : nullptr;
}

void AZoneActor::UpdateSurface()
{
    if (!Surface || !Box) return;

    // In Box's local space: on the top face, covering the footprint. Any actor scale is applied on
    // top by the attachment, so the plane matches the box however the zone was sized.
    const FVector Extent = Box->GetUnscaledBoxExtent();
    Surface->SetRelativeLocation(FVector(0.f, 0.f, Extent.Z));
    Surface->SetRelativeRotation(FRotator::ZeroRotator);
    // The box may be scaled; the margin is in world cm, so convert it to box space
    const FVector BoxScale = Box->GetComponentScale().GetAbs();
    const float MarginX = BoxScale.X > KINDA_SMALL_NUMBER ? SurfaceVisualMargin / BoxScale.X : 0.f;
    const float MarginY = BoxScale.Y > KINDA_SMALL_NUMBER ? SurfaceVisualMargin / BoxScale.Y : 0.f;
    Surface->SetRelativeScale3D(FVector(2.f * (Extent.X + MarginX) / PlaneMeshSize, 2.f * (Extent.Y + MarginY) / PlaneMeshSize, 1.f));
    if (SurfaceVisualMargin > 0.f) Surface->SetCullDistance(0.f);   // never cull the horizon

    UMaterialInterface* Material = GetSurfaceMaterial();
    const bool bVisible = bShowSurface && Material != nullptr;
    if (Material && Surface->GetMaterial(0) != Material)
    {
        Surface->SetMaterial(0, Material);
    }
    Surface->SetVisibility(bVisible);
    Surface->SetHiddenInGame(!bVisible);
}

void AZoneActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    UpdateSurface();      // follows box extent / settings changes in the editor
}

void AZoneActor::PostRegisterAllComponents()
{
    Super::PostRegisterAllComponents();
    UpdateSurface();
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

    UpdateSurface();
    if (bShowSurface && !GetSurfaceMaterial())
    {
        UE_LOG(LogZoneActor, Warning, TEXT("%s has no water surface material (set Surface Material on %s, or Surface Material Override on the zone): the water surface is invisible."),
               *GetName(), Settings ? *Settings->GetName() : TEXT("its settings asset"));
    }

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

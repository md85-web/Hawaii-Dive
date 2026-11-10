#include "FishBase.h"
#include "FishSpeciesData.h"
#include "FishRegistrySubsystem.h"
#include "FishSteeringComponent.h"
#include "ZoneSubsystem.h"
#include "SwimDebug.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "DrawDebugHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogFish, Log, All);

AFishBase::AFishBase()
{
    // Tick is only used for debug drawing in EX 14. Shipping builds never tick.
#if UE_BUILD_SHIPPING
    PrimaryActorTick.bCanEverTick = false;
#else
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;   // RefreshDebugState turns it on only while Swim.Debug is on
#endif

    Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
    SetRootComponent(Mesh);

    // Fish shouldn't block or push the swimmer. EX 15 avoids walls with its own traces.
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetGenerateOverlapEvents(false);

    Steering = CreateDefaultSubobject<UFishSteeringComponent>(TEXT("Steering"));

    DebugLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DebugLabel"));
    DebugLabel->SetupAttachment(Mesh);
    DebugLabel->SetHorizontalAlignment(EHTA_Center);
    DebugLabel->SetVerticalAlignment(EVRTA_TextBottom);
    DebugLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // Ignore the fish's random size and rotation: same readable size, and we aim it at the player
    DebugLabel->SetUsingAbsoluteScale(true);
    DebugLabel->SetUsingAbsoluteRotation(true);
    DebugLabel->SetHiddenInGame(true);
    DebugLabel->SetText(FText::GetEmpty());
}

void AFishBase::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplySpeciesMesh();
}

void AFishBase::ApplySpeciesMesh()
{
    // The species mesh wins when there is one. Otherwise leave whatever mesh was set by hand
    // on the Mesh component (or in a Blueprint subclass) alone instead of clearing it.
    if (Mesh && Species && Species->Mesh)
    {
        Mesh->SetStaticMesh(Species->Mesh.Get());
    }
}

void AFishBase::BeginPlay()
{
    Super::BeginPlay();

    ApplySpeciesMesh();

    if (Species)
    {
        SizeScale = Species->GetRandomScale();
        // Multiply instead of overwrite, so any scale set on the placed actor is kept
        SetActorScale3D(GetActorScale3D() * SizeScale);
    }
    else
    {
        UE_LOG(LogFish, Warning, TEXT("%s has no Species asset assigned"), *GetName());
    }

    UWorld* World = GetWorld();
    UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    if (Registry)
    {
        Registry->RegisterFish(this);
    }
    else
    {
        // Loud on purpose: a missing registry usually means the module was hot-reloaded
        // instead of rebuilt with the editor closed.
        UE_LOG(LogFish, Error, TEXT("%s: no UFishRegistrySubsystem in this world, fish not registered"), *GetName());
        SwimDebug::Screen(SwimDebug::MsgKey::Any, FColor::Red,
            FString::Printf(TEXT("%s: no fish registry - restart the editor after building"), *GetName()), 10.f);
    }

    // Swim animation: start each fish at a random point in its tail beat, so a school isn't in lockstep
    SwimPhaseOffset = FMath::FRand();
    SwimRate = 0.f;
    SwimAmp = 0.f;
    if (Mesh)
    {
        Mesh->SetCustomPrimitiveDataFloat(SwimDataIndex + 0, SwimRate);
        Mesh->SetCustomPrimitiveDataFloat(SwimDataIndex + 1, SwimPhaseOffset);
        Mesh->SetCustomPrimitiveDataFloat(SwimDataIndex + 2, SwimAmp);
    }

    // Debug display: set the refresh rate, match the current Swim.Debug value, and follow future changes
    SetActorTickInterval(DebugUpdateInterval);
    DebugChangedHandle = SwimDebug::OnChanged().AddUObject(this, &AFishBase::RefreshDebugState);
    RefreshDebugState();
}

void AFishBase::RefreshDebugState()
{
    const bool bShow = SwimDebug::IsEnabled();
    SetActorTickEnabled(bShow);
    if (DebugLabel)
    {
        DebugLabel->SetHiddenInGame(!bShow);
    }
    if (bShow)
    {
        UpdateDebugLabel();     // show it now rather than at the next tick
    }
}

void AFishBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    SwimDebug::OnChanged().Remove(DebugChangedHandle);

    if (UWorld* World = GetWorld())
    {
        if (UFishRegistrySubsystem* Registry = World->GetSubsystem<UFishRegistrySubsystem>())
        {
            Registry->UnregisterFish(this);
        }
    }

    Super::EndPlay(EndPlayReason);
}

float AFishBase::GetDepthCm() const
{
    const FVector Location = GetActorLocation();

    // Same answer the player's depth meter gets, so fish and player agree on "depth"
    if (const UWorld* World = GetWorld())
    {
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            FWaterSample Water;
            if (Zones->QueryWater(Location, Water))
            {
                return Water.DepthCm;
            }
        }
    }
    return FallbackSurfaceZ - Location.Z;
}

bool AFishBase::IsInPreferredDepth() const
{
    return Species && Species->IsDepthPreferred(GetDepthCm());
}

void AFishBase::UpdateSwimAnimation(float Speed, bool bSimplified)
{
    const UWorld* World = GetWorld();
    if (!Species || !Mesh || !World) return;

    // Speed as a share of cruise: 0 hovering, 1 cruising, >1 fleeing
    const float Cruise = FMath::Max(1.f, Species->MaxSpeed * Species->CruiseSpeedFraction);
    const float SpeedFrac = Speed / Cruise;
    const float Clamped = FMath::Clamp(SpeedFrac, 0.f, 1.f);

    float Rate = FMath::Lerp(Species->IdleTailBeatHz, Species->CruiseTailBeatHz, Clamped);
    if (SpeedFrac > 1.f) Rate += (SpeedFrac - 1.f) * Species->CruiseTailBeatHz;     // sprinting: beat faster still

    // Far away (LOD): no wiggle at all, and no more updates until the fish is close again
    const float Amp = bSimplified ? 0.f : Species->TailAmplitude * FMath::Lerp(0.35f, 1.f, Clamped);

    const bool bRateChanged = FMath::Abs(Rate - SwimRate) > 0.05f;    // 0.05 Hz: invisible
    const bool bAmpChanged = FMath::Abs(Amp - SwimAmp) > 0.1f;        // 1 mm
    if (!bRateChanged && !bAmpChanged) return;

    if (bRateChanged)
    {
        // The material computes phase = Time x Rate + Offset. Changing Rate alone would make the tail jump,
        // so move Offset so the phase is the same just before and after the change:
        //   Now x OldRate + OldOffset = Now x NewRate + NewOffset
        // Only the fractional part matters (whole cycles look identical), which keeps the number small.
        const double Now = World->GetTimeSeconds();
        SwimPhaseOffset = static_cast<float>(FMath::Fmod(SwimPhaseOffset + Now * (SwimRate - Rate), 1.0));
        SwimRate = Rate;
        Mesh->SetCustomPrimitiveDataFloat(SwimDataIndex + 0, SwimRate);
        Mesh->SetCustomPrimitiveDataFloat(SwimDataIndex + 1, SwimPhaseOffset);
    }
    if (bAmpChanged)
    {
        SwimAmp = Amp;
        Mesh->SetCustomPrimitiveDataFloat(SwimDataIndex + 2, SwimAmp);
    }
}

FString AFishBase::GetSpeciesLabel() const
{
    return Species ? Species->GetLabel() : FString(TEXT("<no species>"));
}

void AFishBase::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateDebugLabel();
}

void AFishBase::UpdateDebugLabel()
{
    if (!DebugLabel) return;

    FString Text;
    FColor Color = FColor::Red;

    if (!Species)
    {
        Text = TEXT("NO SPECIES ASSET");
    }
    else
    {
        const float DepthCm = GetDepthCm();
        Color = Species->IsDepthPreferred(DepthCm) ? FColor::Green : FColor::Red;   // green = in band
        if (Steering && Steering->IsFleeing()) Color = FColor::Orange;              // orange = scared
        const bool bFleeing = Steering && Steering->IsFleeing();
        Text = FString::Printf(TEXT("%s%s\n%.1f m  [%.1f-%.1f m]  x%.2f"),
                               *GetSpeciesLabel(), bFleeing ? TEXT("  FLEEING") : TEXT(""), DepthCm / 100.f,
                               Species->PreferredDepthMin / 100.f, Species->PreferredDepthMax / 100.f,
                               SizeScale);

        // Flee radius in the species colour (EX 15 uses this distance). Lines do render in VR.
        // A one-frame line would flicker when we only refresh every DebugUpdateInterval, so it lives
        // slightly longer than one interval and the next refresh overlaps it.
        const float LineLife = DebugUpdateInterval > 0.f ? DebugUpdateInterval * 1.2f : -1.f;
        DrawDebugCircle(GetWorld(), GetActorLocation(), Species->FleeDistance, 32,
                        Species->DebugColor.ToFColor(true), false, LineLife, 0, 1.f,
                        FVector(1.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), false);
    }

    DebugLabel->SetText(FText::FromString(Text));
    DebugLabel->SetTextRenderColor(Color);
    DebugLabel->SetWorldSize(DebugLabelSize);

    // Sit just above the mesh
    FVector Origin, Extent;
    Mesh->Bounds.GetBox().GetCenterAndExtents(Origin, Extent);
    if (Extent.IsNearlyZero()) Origin = GetActorLocation();
    DebugLabel->SetWorldLocation(Origin + FVector(0.f, 0.f, Extent.Z + 10.f));

    // Billboard: face the player's camera (the headset in VR). Text faces +X, so point +X at the camera.
    if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
    {
        if (PC->PlayerCameraManager)
        {
            const FVector ToCamera = PC->PlayerCameraManager->GetCameraLocation() - DebugLabel->GetComponentLocation();
            DebugLabel->SetWorldRotation(FRotator(0.f, ToCamera.Rotation().Yaw, 0.f));
        }
    }
}

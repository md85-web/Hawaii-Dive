#include "UnderwaterSensor.h"
#include "ZoneActor.h"
#include "ZoneSubsystem.h"
#include "SwimDebug.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PostProcessComponent.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

AUnderwaterSensor::AUnderwaterSensor()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera has moved this frame

    PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
    SetRootComponent(PostProcess);
    PostProcess->bUnbound = true;   // affects the whole level, no volume needed
    PostProcess->BlendWeight = 1.f; // the material's own Lerp does the fading
}

void AUnderwaterSensor::BeginPlay()
{
    Super::BeginPlay();

    CurrentBlend = 0.f; // always start dry

    if (PostProcessMaterial)
    {
        PostProcess->Settings.AddBlendable(PostProcessMaterial.Get(), 1.f);
    }

    PushBlend(0.f);
    PushSurface(0.f);
}

void AUnderwaterSensor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    PushBlend(0.f);
    Super::EndPlay(EndPlayReason);
}

void AUnderwaterSensor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    UWorld* World = GetWorld();
    const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
    if (!World || !Cam) return;

    const FVector CamPos = Cam->GetCameraLocation();

    float Target = 0.f;
    if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
    {
        // Footprint-only (inside QueryWater), so being below the box bottom still counts as underwater
        FWaterSample Water;
        if (Zones->QueryWater(CamPos, Water))
        {
            PushSurface(Water.SurfaceZ);
            Target = Water.DepthCm > 0.f ? 1.f : 0.f;
        }
    }

    CurrentBlend = FMath::FInterpTo(CurrentBlend, Target, DeltaSeconds, InterpSpeed);
    PushBlend(CurrentBlend);

    SwimDebug::Screen(SwimDebug::MsgKey::Underwater, FColor::Cyan,
        FString::Printf(TEXT("UnderwaterBlend: %.3f (target %.0f)"), CurrentBlend, Target));
}

void AUnderwaterSensor::PushBlend(float Blend)
{
    if (!Collection || !GetWorld()) return;
    if (UMaterialParameterCollectionInstance* Inst = GetWorld()->GetParameterCollectionInstance(Collection))
    {
        Inst->SetScalarParameterValue(BlendParamName, Blend);
    }
}

void AUnderwaterSensor::PushSurface(float SurfaceZ)
{
    if (!Collection || !GetWorld()) return;
    if (UMaterialParameterCollectionInstance* Inst = GetWorld()->GetParameterCollectionInstance(Collection))
    {
        Inst->SetScalarParameterValue(SurfaceParamName, SurfaceZ);
    }
}

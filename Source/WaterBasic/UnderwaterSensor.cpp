#include "UnderwaterSensor.h"
#include "Components/PostProcessComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnderwaterSensor, Log, All);

AUnderwaterSensor::AUnderwaterSensor()
{
    PrimaryActorTick.bCanEverTick = false;

    PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
    SetRootComponent(PostProcess);
    PostProcess->bUnbound = false;     // must not add anything to the view any more
    PostProcess->BlendWeight = 0.f;
}

void AUnderwaterSensor::BeginPlay()
{
    Super::BeginPlay();

    // Belt and braces: whatever the saved level says, contribute nothing
    if (PostProcess)
    {
        PostProcess->Settings.WeightedBlendables.Array.Empty();
        PostProcess->BlendWeight = 0.f;
        PostProcess->bEnabled = false;
    }

    UE_LOG(LogUnderwaterSensor, Warning,
           TEXT("%s is a retired AUnderwaterSensor and does nothing; UWaterAtmosphereSubsystem handles the water now. ")
           TEXT("Delete it from this level."), *GetName());
}

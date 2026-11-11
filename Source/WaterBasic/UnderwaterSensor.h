#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UnderwaterSensor.generated.h"

class UMaterialParameterCollection;
class UMaterialInterface;
class UPostProcessComponent;

// RETIRED (water fog plan, step 5). UWaterAtmosphereSubsystem now does all of this job:
// UnderwaterBlend, SurfaceZ, the post-process material, plus the depth/habitat fog.
//
// The class stays only so L_Hilo_Bay_Test and SwimmingTest still load. A placed sensor does
// nothing and logs a warning; delete it from those levels, then this file can go.
UCLASS(NotPlaceable, meta = (DisplayName = "Underwater Sensor (retired)"))
class WATERBASIC_API AUnderwaterSensor : public AActor
{
    GENERATED_BODY()

public:
    AUnderwaterSensor();

    // Kept so existing levels load without property warnings. Not used.
    UPROPERTY(VisibleAnywhere, Category = "Retired")
    TObjectPtr<UMaterialParameterCollection> Collection;

    UPROPERTY(VisibleAnywhere, Category = "Retired")
    TObjectPtr<UMaterialInterface> PostProcessMaterial;

    UPROPERTY(VisibleAnywhere, Category = "Retired")
    float InterpSpeed = 12.f;

    UPROPERTY(VisibleAnywhere, Category = "Retired")
    FName BlendParamName = TEXT("UnderwaterBlend");

    UPROPERTY(VisibleAnywhere, Category = "Retired")
    FName SurfaceParamName = TEXT("SurfaceZ");

protected:
    virtual void BeginPlay() override;

private:
    // Kept (empty) so the saved component in existing levels still has somewhere to load into
    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<UPostProcessComponent> PostProcess;
};

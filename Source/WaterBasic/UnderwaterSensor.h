#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UnderwaterSensor.generated.h"

class UMaterialParameterCollection;
class UMaterialInterface;
class UPostProcessComponent;

UCLASS()
class WATERBASIC_API AUnderwaterSensor : public AActor
{
    GENERATED_BODY()

public:
    AUnderwaterSensor();
    virtual void Tick(float DeltaSeconds) override;

    // MPC that holds UnderwaterBlend and SurfaceZ
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Underwater|MPC")
    TObjectPtr<UMaterialParameterCollection> Collection;

    // Post-process material to run (M_UnderwaterPP)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Underwater|MPC")
    TObjectPtr<UMaterialInterface> PostProcessMaterial;

    // FInterpTo speed. 12 reaches ~91% in 0.2 s (1 - e^(-12 * 0.2)).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Underwater", meta = (ClampMin = "0.1"))
    float InterpSpeed = 12.f;

    UPROPERTY(EditAnywhere, Category = "Underwater|MPC")
    FName BlendParamName = TEXT("UnderwaterBlend");

    UPROPERTY(EditAnywhere, Category = "Underwater|MPC")
    FName SurfaceParamName = TEXT("SurfaceZ");

    UPROPERTY(BlueprintReadOnly, Category = "Underwater")
    float CurrentBlend = 0.f;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<UPostProcessComponent> PostProcess;

    void PushBlend(float Blend);
    void PushSurface(float SurfaceZ);
};

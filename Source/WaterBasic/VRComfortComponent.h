#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VRComfortComponent.generated.h"

class USwimMovementComponent;
class UCameraComponent;
class USceneComponent;
class UMaterialParameterCollection;

UCLASS(ClassGroup = (VR), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UVRComfortComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UVRComfortComponent();

    void Initialize(USwimMovementComponent* InSwim, UCameraComponent* InCamera, USceneComponent* InOrigin);

    // Rotates the tracking origin about the head. +1 = right, -1 = left.
    void SnapTurn(float Direction);

    // Leave empty to borrow the Collection from the AUnderwaterSensor in the level
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comfort|Vignette")
    TObjectPtr<UMaterialParameterCollection> Collection;

    UPROPERTY(EditAnywhere, Category = "Comfort|Vignette")
    FName VignetteParamName = TEXT("VignetteStrength");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comfort|Vignette")
    bool bVignetteEnabled = true;

    // Vignette value at full swim speed (0 to 1)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comfort|Vignette", meta = (ClampMin = "0", ClampMax = "1"))
    float MaxVignette = 0.6f;

    // Speeds below this (cm/s) give no vignette
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comfort|Vignette", meta = (ClampMin = "0"))
    float VignetteMinSpeed = 30.f;

    // FInterpTo speeds: close in fast, open slowly
    UPROPERTY(EditAnywhere, Category = "Comfort|Vignette", meta = (ClampMin = "0.1"))
    float VignetteInSpeed = 6.f;

    UPROPERTY(EditAnywhere, Category = "Comfort|Vignette", meta = (ClampMin = "0.1"))
    float VignetteOutSpeed = 2.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comfort|Turn", meta = (ClampMin = "5", ClampMax = "180"))
    float SnapTurnAngle = 45.f;

    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTickFunction) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void PushVignette(float Value);

    TWeakObjectPtr<USwimMovementComponent> Swim;
    TWeakObjectPtr<UCameraComponent> Camera;
    TWeakObjectPtr<USceneComponent> Origin;

    float CurrentVignette = 0.f;
    bool bWarnedMissingParam = false;
};

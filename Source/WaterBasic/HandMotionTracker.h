#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HandMotionTracker.generated.h"

class USceneComponent;

UCLASS(ClassGroup = (VR), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UHandMotionTracker : public UActorComponent
{
    GENERATED_BODY()

public:
    UHandMotionTracker();

    // Call once from the pawn: which component to track, and the space to measure in
    void Initialize(USceneComponent* InTracked, USceneComponent* InOrigin);

    // Smoothed velocity in the origin's local space (cm/s). Unaffected by the origin moving.
    UFUNCTION(BlueprintPure, Category = "Hand")
    FVector GetLocalVelocity() const { return LocalVelocity; }

    // The same velocity rotated by the origin's orientation (cm/s, world directions)
    UFUNCTION(BlueprintPure, Category = "Hand")
    FVector GetWorldVelocity() const;

    UFUNCTION(BlueprintPure, Category = "Hand")
    float GetLocalSpeed() const { return LocalVelocity.Size(); }

    // Averaging window in seconds. Bigger = smoother but laggier.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand", meta = (ClampMin = "0.02", ClampMax = "0.5"))
    float SmoothingWindow = 0.1f;

    // Logs the peak hand speed once per second
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand|Debug")
    bool bLogPeakSpeed = false;

    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTickFunction) override;

private:
    struct FSample
    {
        FVector Position;   // origin-local, cm
        float Time;         // seconds on this component's own clock
    };

    TArray<FSample> Samples;
    TWeakObjectPtr<USceneComponent> Tracked;
    TWeakObjectPtr<USceneComponent> Origin;

    FVector LocalVelocity = FVector::ZeroVector;
    float Clock = 0.f;
    float PeakSpeed = 0.f;
    float PeakLogTimer = 0.f;
};

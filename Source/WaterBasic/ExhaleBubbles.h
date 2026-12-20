#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ExhaleBubbles.generated.h"

class UCameraComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class USwimMovementComponent;

// Exhale bubbles from the diver's mouth. Small bursts while underwater with the air tank on.
// Free divers (no tank) get none. The Rebreather upgrade cuts them down. Timed like breaths:
// longer gaps when still, a little shorter when swimming hard.
//
// Add to the swim pawn. It finds the camera and swim component on its owner itself.
// Bubbles are a fixed pool of tiny unlit spheres, left in the water (not carried with the head).
// No collision, no shadows, no per-tick allocations.
UCLASS(ClassGroup = (Swim), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UExhaleBubbles : public UActorComponent
{
    GENERATED_BODY()

public:
    UExhaleBubbles();

    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    // The bubble rule in one place. 0 with no tank (free diving). With a tank: a random burst of
    // MinBubblesPerBurst..MaxBubblesPerBurst, scaled by the Rebreather share for that level.
    // Scaled counts use stochastic rounding, so the average matches the share exactly.
    int32 ComputeBubblesPerBurst(bool bHasTank, int32 RebreatherLevel) const;

    // Turn emitting on or off. Off stops the tick and clears the bubbles in the water.
    UFUNCTION(BlueprintCallable, Category = "Exhale Bubbles")
    void SetBubblesEnabled(bool bOn);

    // ---- Burst size (air tank, no rebreather) ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Burst", meta = (ClampMin = "0", ClampMax = "24"))
    int32 MinBubblesPerBurst = 3;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Burst", meta = (ClampMin = "0", ClampMax = "24"))
    int32 MaxBubblesPerBurst = 6;

    // ---- Burst timing (seconds between bursts at a normal pace) ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Timing", meta = (ClampMin = "0.5", Units = "s"))
    float BurstIntervalMin = 2.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Timing", meta = (ClampMin = "0.5", Units = "s"))
    float BurstIntervalMax = 4.f;

    // Gap multiplier when floating still (breathing slowly) and when swimming at HardSwimSpeed or faster
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Timing", meta = (ClampMin = "0.1"))
    float StillIntervalScale = 1.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Timing", meta = (ClampMin = "0.1"))
    float HardSwimIntervalScale = 0.8f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Timing", meta = (ClampMin = "1", Units = "cm/s"))
    float HardSwimSpeed = 300.f;

    // ---- Rebreather: average share of a normal burst (level 1 and level 2+) ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Rebreather", meta = (ClampMin = "0", ClampMax = "1"))
    float RebreatherOneShare = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Rebreather", meta = (ClampMin = "0", ClampMax = "1"))
    float RebreatherTwoShare = 0.10f;

    // ---- Where the bubbles start: from the eye, in the head's yaw frame (x forward, y right, z up, cm) ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look")
    FVector MouthOffset = FVector(12.f, 0.f, -10.f);

    // ---- Each bubble ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0.1", Units = "s"))
    float BubbleLifeMin = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0.1", Units = "s"))
    float BubbleLifeMax = 2.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0", Units = "cm/s"))
    float BubbleRiseMin = 35.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0", Units = "cm/s"))
    float BubbleRiseMax = 55.f;

    // Diameter in cm (0.4 to 1.2 cm: tiny)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0.05", Units = "cm"))
    float BubbleSizeMin = 0.4f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0.05", Units = "cm"))
    float BubbleSizeMax = 1.2f;

    // Wobble: angular speed (rad/s) and sideways push (cm/s), which makes a small sway as the bubble rises
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0"))
    float WobbleSpeed = 4.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look", meta = (ClampMin = "0", Units = "cm/s"))
    float WobbleSway = 10.f;

    // Tint for the shared glow material (dimmed as each bubble fades)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Exhale Bubbles|Look")
    FLinearColor BubbleColor = FLinearColor(0.35f, 0.45f, 0.55f);

    // Fixed pool size: the most bubbles alive at once (Quest: keep this small)
    static constexpr int32 PoolSize = 24;

private:
    struct FBubble
    {
        FVector Pos = FVector::ZeroVector;   // world position
        float Age = 0.f;
        float Life = 0.f;                    // 0 = free slot
        float Size = 1.f;                    // diameter in cm
        float Rise = 40.f;                   // cm/s
        float Phase = 0.f;                   // wobble phase
    };

    void SpawnBubble(const FVector& Mouth);
    float GetBurstIntervalScale(float SwimSpeed) const;
    void HideAll();

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Pool;

    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Mids;

    TArray<FBubble> Bubbles;
    TWeakObjectPtr<UCameraComponent> Camera;
    TWeakObjectPtr<USwimMovementComponent> Swim;

    FVector LastEye = FVector::ZeroVector;
    float Speed = 0.f;          // cm/s, smoothed
    float BurstTimer = 0.f;
    int32 NextSlot = 0;
    bool bWasEmitting = false;
};

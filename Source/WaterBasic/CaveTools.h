#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CaveTools.generated.h"

class UStaticMeshComponent;

// A chemical light stick dropped in the water. Glows green, sinks slowly, lights the cave rock for a couple of minutes.
UCLASS()
class WATERBASIC_API AGlowStick : public AActor
{
    GENERATED_BODY()

public:
    AGlowStick();
    void Toss(const FVector& Velocity) { Drift = Velocity; }
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    float GetPower() const;

    UPROPERTY(EditAnywhere, Category = "Glow")
    float BurnSeconds = 150.f;

private:
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Tube;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Halo;

    FVector Drift = FVector::ZeroVector;
    float Age = 0.f;
    bool bResting = false;
};

// A harpoon bolt. Flies straight, kills the cave creatures it meets, sticks in rock and is gone a few seconds later.
UCLASS()
class WATERBASIC_API AHarpoonShot : public AActor
{
    GENERATED_BODY()

public:
    AHarpoonShot();
    void Launch(const FVector& Direction, float Speed);
    virtual void Tick(float DeltaSeconds) override;

private:
    FVector Velocity = FVector::ZeroVector;
    float Age = 0.f;
    bool bStuck = false;
};

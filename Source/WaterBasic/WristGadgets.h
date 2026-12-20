#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "WristGadgets.generated.h"

class UTextRenderComponent;
class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

// Right-wrist dive watch: depth, air (breath), scooter battery, danger warnings.
// 3D text, refreshed 5 times a second. Attach to the right controller.
UCLASS(ClassGroup = (Swim), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UWristWatch : public USceneComponent
{
    GENERATED_BODY()

public:
    UWristWatch();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Watch", meta = (Units = "cm"))
    float TextSize = 1.5f;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void Refresh();

    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> Text;

    FTimerHandle RefreshTimer;
};

// Left-wrist compass (a Skill Tree unlock). An arrow in 3D that points at the nearest fish of a species
// you have not photographed yet, with the distance under it. Tracker tiers extend its range and name the species.
UCLASS(ClassGroup = (Swim), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UWristCompass : public USceneComponent
{
    GENERATED_BODY()

public:
    UWristCompass();

    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void Build();
    void SetShown(bool bShow);
    void FindTarget();

    UPROPERTY(Transient)
    TObjectPtr<USceneComponent> Pivot;
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Shaft;
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Head;
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Dial;
    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> Label;
    UPROPERTY(Transient)
    TObjectPtr<UStaticMesh> CubeMesh;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> ColorMaterial;

    TWeakObjectPtr<AActor> Target;
    FString TargetName;
    float SearchTimer = 0.f;
    bool bShown = false;
    bool bHasTarget = false;
    float Angle = 0.f;
};

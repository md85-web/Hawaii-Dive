#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FishBase.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class UFishSpeciesData;
class UFishSteeringComponent;

// A single fish. Deliberately a plain actor with no AI controller: behavior arrives in EX 15
// as a steering component, which scales to schools far better than one controller per fish.
//
// Lifecycle mirrors AZoneActor: register with UFishRegistrySubsystem in BeginPlay,
// unregister in EndPlay (which also runs when the fish is destroyed at runtime).
UCLASS()
class WATERBASIC_API AFishBase : public AActor
{
    GENERATED_BODY()

public:
    AFishBase();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> Mesh;

    // World-space debug label over the fish. Real 3D text, so it shows in the VR headset
    // (DrawDebugString is flat screen text and does not render in VR).
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UTextRenderComponent> DebugLabel;

    // Movement: wander, flee, school (EX 15)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UFishSteeringComponent> Steering;

    // Height of the label text in cm
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fish|Debug", meta = (ClampMin = "1.0", Units = "cm"))
    float DebugLabelSize = 8.f;

    // How often the debug label and flee ring refresh (seconds). 0 = every frame.
    // The fish only ticks at all while Swim.Debug is on.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fish|Debug", meta = (ClampMin = "0.0", Units = "s"))
    float DebugUpdateInterval = 0.1f;

    // Everything species-specific comes from here
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fish")
    TObjectPtr<UFishSpeciesData> Species = nullptr;

    // Used only when the fish isn't over any zone (same fallback the dive loop uses). World Z (cm).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fish")
    float FallbackSurfaceZ = 0.f;

    // Picked once in BeginPlay from the species' size range
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Fish")
    float SizeScale = 1.f;

    UFUNCTION(BlueprintPure, Category = "Fish")
    UFishSpeciesData* GetSpecies() const { return Species; }

    // depth = surface - Z, using the zone the fish is in (cm, positive = below the surface)
    UFUNCTION(BlueprintPure, Category = "Fish")
    float GetDepthCm() const;

    UFUNCTION(BlueprintPure, Category = "Fish")
    bool IsInPreferredDepth() const;

    // Species display name, or "<no species>"
    FString GetSpeciesLabel() const;

    // ---- Swim animation (EX 15 stretch) ----
    // The fish material bends the mesh with a sine wave (World Position Offset). This feeds it through
    // Custom Primitive Data, so there's no material instance per fish:
    //   [SwimDataIndex + 0] SwimRate    tail beats per second
    //   [SwimDataIndex + 1] SwimPhase   phase offset in cycles   (material: phase = Time x SwimRate + SwimPhase)
    //   [SwimDataIndex + 2] SwimAmp     tail swing in cm (0 = still; far fish get 0)
    // See the project doc "fish-swim-animation-material" for the material setup.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fish|Swim Animation", meta = (ClampMin = "0"))
    int32 SwimDataIndex = 0;

    // Called by the steering component after it moves the fish. bSimplified (far away) stops the wiggle.
    // Only touches the render state when the beat rate or swing changes noticeably.
    void UpdateSwimAnimation(float Speed, bool bSimplified);

protected:
    // Runs in the editor too, so the mesh updates as soon as you pick a species
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    void ApplySpeciesMesh();
    void UpdateDebugLabel();

    // Turns tick and the label on or off to match Swim.Debug. Called at BeginPlay and on every change.
    void RefreshDebugState();

    FDelegateHandle DebugChangedHandle;

    // What the material currently has, so small changes don't cost a render-state update
    float SwimRate = 0.f;
    float SwimPhaseOffset = 0.f;
    float SwimAmp = 0.f;
};

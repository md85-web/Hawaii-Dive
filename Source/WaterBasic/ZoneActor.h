#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZoneActor.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UZoneSettings;

UCLASS()
class WATERBASIC_API AZoneActor : public AActor
{
    GENERATED_BODY()

public:
    AZoneActor();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UBoxComponent> Box;

    // The visible water surface: a flat plane on the top face of Box, sized to its footprint.
    // Placed and sized automatically; don't move it by hand.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> Surface;

    // Designer-facing settings. Swap this to change name, colour and drag.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone")
    TObjectPtr<UZoneSettings> Settings = nullptr;

    // Used only when Settings is empty
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Fallback")
    FName ZoneName = TEXT("Zone");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Fallback")
    FColor DebugColor = FColor::Cyan;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Fallback")
    float DragCoefficient = 0.f;

    // Higher wins when zones overlap
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone")
    int32 Priority = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Debug")
    float LineThickness = 4.f;

    // ---- Water surface ----

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Surface")
    bool bShowSurface = true;

    // Use this material for this zone only, instead of the settings asset's Surface Material
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Surface")
    TObjectPtr<UMaterialInterface> SurfaceMaterialOverride = nullptr;

    // Draw the surface this far (cm) past the box on every side, e.g. out to the horizon.
    // Visual only: swimming, fog and fish still use the box.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone|Surface", meta = (ClampMin = "0"))
    float SurfaceVisualMargin = 0.f;

    // The surface material in use (override, else the settings asset's), or null for none
    UMaterialInterface* GetSurfaceMaterial() const;

    // Re-fits the surface plane to the box and re-applies its material
    void UpdateSurface();

    virtual void OnConstruction(const FTransform& Transform) override;

    // Also fit the surface as soon as the zone's components register (level load in the editor,
    // spawning, streaming), so zones placed before the surface existed don't need a manual refresh
    virtual void PostRegisterAllComponents() override;

    // Effective values: from Settings if assigned, else the fallbacks above
    FName GetZoneName() const;
    FColor GetZoneColor() const;
    float GetDragCoefficient() const;

    // bIgnoreHeight = true tests only the X/Y footprint
    bool ContainsPoint(const FVector& WorldPosition, bool bIgnoreHeight = false) const;

    // World Z (cm) of the top face of the box = the water surface
    float GetSurfaceZ() const;

    float GetVolume() const;

    virtual bool ShouldTickIfViewportsOnly() const override { return true; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;
};

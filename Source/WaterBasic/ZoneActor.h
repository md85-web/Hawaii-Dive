#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZoneActor.generated.h"

class UBoxComponent;
class UZoneSettings;

UCLASS()
class WATERBASIC_API AZoneActor : public AActor
{
    GENERATED_BODY()

public:
    AZoneActor();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UBoxComponent> Box;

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

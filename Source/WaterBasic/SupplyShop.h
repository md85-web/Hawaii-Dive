#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SupplyShop.generated.h"

class ASupplyItem;
class UTextRenderComponent;
class UMaterialInterface;
class UStaticMesh;

// The dive supply stall in the hub. Picking an item up off the counter buys it with photo points; putting it back
// on the counter refunds it. Rows come from SupplyItems.h.
UCLASS()
class WATERBASIC_API ASupplyShop : public AActor
{
    GENERATED_BODY()

public:
    ASupplyShop();
    // Rebuild the signs and put a new item out wherever one was taken
    void Refresh();

    UPROPERTY(Transient)
    TArray<TObjectPtr<ASupplyItem>> Shelf;

    // Taken off the counter but not kept or put back yet: no replacement is put out meanwhile
    TSet<FName> Pending;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UPROPERTY()
    TObjectPtr<USceneComponent> Root;
    UPROPERTY()
    TObjectPtr<UStaticMesh> Cube;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> Color;
};

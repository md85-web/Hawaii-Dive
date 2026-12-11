#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DiveMenu.generated.h"

class USceneComponent;
class UStaticMesh;
class UMaterialInterface;
class UHandTouchPad;

// The in-game menu, opened with the left controller's menu button (AVRSwimPawn::ToggleMenu).
// A small panel that appears in front of the visitor with three hold-to-press buttons:
//   Resume          closes the menu
//   Return to Hub   loads the hub (not shown in the hub itself)
//   Exit Game       closes the game
// It faces +X (back toward the visitor) and is attached to the pawn, so it swims along with you.
UCLASS()
class WATERBASIC_API ADiveMenu : public AActor
{
    GENERATED_BODY()

public:
    ADiveMenu();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneComponent> Root;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float ResumeHoldSeconds = 0.4f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float HubHoldSeconds = 1.0f;

    // Longest, so the game isn't closed by brushing past it
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float ExitHoldSeconds = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "20.0", Units = "cm"))
    float Width = 44.f;

    UFUNCTION(BlueprintCallable, Category = "Menu")
    void Close();

protected:
    virtual void BeginPlay() override;

private:
    UFUNCTION()
    void HandlePadPressed(UHandTouchPad* Pad);

    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> ColorMaterial;
};

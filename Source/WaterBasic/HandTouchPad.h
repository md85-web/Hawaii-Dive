#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "InputCoreTypes.h"
#include "HandTouchPad.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;
class UHandTouchPad;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHandTouchPadPressed, UHandTouchPad*, Pad);

// A button you press by holding a hand (a motion controller) inside it for HoldSeconds.
// No collision, no new input: every frame it checks where the player's controllers are.
// Used by the hub's site board and the in-game menu.
//
// The box is centred on this component: +X is the side the player stands on.
// Optional visuals: a fill bar that grows while you hold, and a label whose text changes.
UCLASS(ClassGroup = (Dive), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UHandTouchPad : public USceneComponent
{
    GENERATED_BODY()

public:
    UHandTouchPad();

    // Half size of the touch box, in this component's space (X = depth toward the player)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Touch Pad", meta = (Units = "cm"))
    FVector Extent = FVector(10.f, 30.f, 6.f);

    // Pressing by holding a hand in the box is off: pads are pointed at with the controller's laser and pressed with the
    // trigger (see AVRSwimPawn). Turn on to also allow the old hold-a-hand-in-the-box press.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Touch Pad")
    bool bTouchToPress = false;

    // Every live pad, for the pawn's pointer
    static const TArray<TWeakObjectPtr<UHandTouchPad>>& GetAll();

    // Ray (world space) against this pad's button face. True with the distance if it hits.
    bool RayHit(const FVector& Origin, const FVector& Dir, float MaxDist, float& OutDist) const;

    // Highlight while the laser rests on it
    void SetHovered(bool bInHovered) { bHovered = bInHovered; }
    bool IsHovered() const { return bHovered; }

    // The trigger was pressed on it
    void PressFromPointer(EControllerHand Hand);

    // How long a hand has to stay in the box (only if bTouchToPress)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Touch Pad", meta = (ClampMin = "0.0", Units = "s"))
    float HoldSeconds = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Touch Pad")
    bool bEnabled = true;

    // Controller rumble while holding (0 = off). Rises to this as the hold completes.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Touch Pad", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float HapticAmplitude = 0.4f;

    // Something the owner can use to tell its pads apart (the site index on the board)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Touch Pad")
    int32 PadIndex = 0;

    // Broadcast once per hold; the hand has to leave the box before the pad can fire again
    UPROPERTY(BlueprintAssignable, Category = "Touch Pad")
    FOnHandTouchPadPressed OnPressed;

    // 0 = untouched, 1 = pressed
    UFUNCTION(BlueprintPure, Category = "Touch Pad")
    float GetProgress() const { return Progress; }

    // Optional fill bar: a box mesh (in the same parent space as the bar's left edge) that grows
    // toward -Y from LeftY to LeftY - FullWidth as the hold progresses. Hidden at 0.
    void SetFillBar(UStaticMeshComponent* InFill, float InLeftY, float InFullWidth);

    // Optional label: IdleText normally, HoldText (with a percentage) while held
    void SetLabel(UTextRenderComponent* InLabel, const FString& InIdleText, const FString& InHoldText);

    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void UpdateVisuals();
    void SetHaptics(float Amplitude, EControllerHand Hand);
    void StopHaptics();

    float Progress = 0.f;
    bool bHovered = false;
    bool bLatched = false;               // fired; waiting for the hand to leave
    bool bHapticsOn = false;
    EControllerHand HapticHand = EControllerHand::Left;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> Fill;
    float FillLeftY = 0.f;
    float FillFullWidth = 0.f;

    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> Label;
    FString IdleText;
    FString HoldText;
    float ShownProgress = -1.f;
};

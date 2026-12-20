#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "DiveSubsystem.h"
#include "DiveWristDisplay.generated.h"

class UPhotoCameraComponent;
class UTextRenderComponent;

// Live dive readout on the left wrist (EX 18): dive time, depth, film, score, species found,
// the surfacing countdown, and the dive summary when a dive ends.
//
// Real 3D text (a TextRender it creates under itself), so it shows in the headset. Updates 4 times a second on a timer, not every frame.
// The pawn's left trigger shows/hides it. Move or rotate it in BP_VRSwimPawn to sit where you look.
UCLASS(ClassGroup = (Swim), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UDiveWristDisplay : public USceneComponent
{
    GENERATED_BODY()

public:
    UDiveWristDisplay();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wrist Display", meta = (ClampMin = "0.5", Units = "Hz"))
    float RefreshHz = 4.f;

    // Letter height (never drawn smaller than 2 cm: kids need big letters)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wrist Display", meta = (ClampMin = "0.2", Units = "cm"))
    float TextSize = 2.2f;

    // How long the end-of-dive summary stays up
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wrist Display", meta = (ClampMin = "0.0", Units = "s"))
    float SummarySeconds = 8.f;

    UFUNCTION(BlueprintCallable, Category = "Wrist Display")
    void ToggleShown();

    UFUNCTION(BlueprintCallable, Category = "Wrist Display")
    void Refresh();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UFUNCTION()
    void HandleDiveEnded(const FDiveSummary& Summary);

    UFUNCTION()
    void HandleDiveStateChanged(EDiveState NewState);

    // The lens of the camera the pawn spawned (film count). Null if there is none.
    UPhotoCameraComponent* FindLens() const;

    void SetDisplay(const FString& InText, const FColor& Color);

    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> Text;

    FTimerHandle RefreshTimer;
    double SummaryUntil = 0.0;
    bool bShown = true;
};

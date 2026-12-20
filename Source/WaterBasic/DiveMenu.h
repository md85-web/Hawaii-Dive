#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DiveMenu.generated.h"

class USceneComponent;
class UStaticMesh;
class UMaterialInterface;
class UHandTouchPad;
class UPointLightComponent;

// The in-game menu, opened with the left controller's menu button (AVRSwimPawn::ToggleMenu).
// A panel that appears in front of the visitor, made for kids: big colour-coded buttons you point at and press with the trigger.
// Pages: Main, Upgrades (six branch tabs, short tab names), My Gear, Journal, Settings (Easy / Standard swimming), Dev tools (testing builds).
// Upgrade boxes are green when you can buy them, grey when you cannot, gold when maxed. Every sub page has the same Back button, top right.
// It faces +X (back toward the visitor) and is attached to the pawn, so it swims along with you.
// While it is open the diver's torch is off (its beam glared on the panel) and comes back on when it closes. Deep down,
// where no daylight reaches, the menu brings its own soft, unshadowed light so the panel stays readable.
UCLASS()
class WATERBASIC_API ADiveMenu : public AActor
{
    GENERATED_BODY()

public:
    ADiveMenu();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneComponent> Root;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float ResumeHoldSeconds = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float HubHoldSeconds = 0.6f;

    // Longest, so the game isn't closed by brushing past it
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float ExitHoldSeconds = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "20.0", Units = "cm"))
    float Width = 44.f;

    // Water depth where the menu's own light starts to fade in, and where it is at full brightness
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu|Light", meta = (ClampMin = "0.0", Units = "cm"))
    float DarkLightStartDepth = 600.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu|Light", meta = (ClampMin = "0.0", Units = "cm"))
    float DarkLightFullDepth = 1800.f;

    // Full brightness of the menu light (unitless, no inverse-square falloff, so the whole panel is lit evenly)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu|Light", meta = (ClampMin = "0.0"))
    float DarkLightIntensity = 6.f;

    UFUNCTION(BlueprintCallable, Category = "Menu")
    void Close();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    // Builds the panel for the current page (all parts are tagged, so they can be thrown away and rebuilt)
    void BuildPage();
    void BuildMainPage();
    void BuildTreePage();
    void BuildCharacterPage();   // equipment slots
    void BuildSettingsPage();    // swimming options
    void BuildJournalPage();   // goals, best pictures, species
    void SwitchPage(int32 NewPage);
    // Shared pieces: frame + title + subtitle (+ Back button), and a colour-coded pad that is bound to HandlePadPressed
    void AddHeader(float PanelW, float PanelH, const FString& Title, const FString& Sub, const FColor& SubColor,
                   bool bWithBack, const FLinearColor& Accent);
    UHandTouchPad* AddButton(int32 PadId, const FVector& Centre, float W, float H, const FString& Label, float LabelSize,
                             float HoldSecs, const FLinearColor& Base, const FLinearColor& Fill, const FLinearColor& Accent, float Slack);
#if !UE_BUILD_SHIPPING
    void BuildDevPage();   // dev tools page: compiled out of shipping builds
#endif

    int32 Page = 0;
    int32 JournalTab = 0;
    int32 TreeBranch = 0;   // which tab of the Upgrades page is open
    int32 TreePage = 0;     // page within that branch (3 upgrades per page)
    FString Notice;
    FColor NoticeColor = FColor(120, 255, 160);

    UFUNCTION()
    void HandlePadPressed(UHandTouchPad* Pad);

    // Fades the panel light with the water depth (on a timer, the menu does not tick)
    void UpdateDarkLight();

    UPROPERTY(VisibleAnywhere, Category = "Components")
    TObjectPtr<UPointLightComponent> DarkLight;

    FTimerHandle DarkLightTimer;
    bool bTorchWasOn = false;   // the torch was on when the menu opened, so it goes back on when it closes

    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> ColorMaterial;
};

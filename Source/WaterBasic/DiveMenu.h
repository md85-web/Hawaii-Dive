#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DiveMenu.generated.h"

class USceneComponent;
class UStaticMesh;
class UMaterialInterface;
class UHandTouchPad;

// The in-game menu, opened with the left controller's menu button (AVRSwimPawn::ToggleMenu).
// A panel that appears in front of the visitor, made for kids: big colour-coded buttons you point at and press with the trigger.
// Pages: Main, Upgrades (six branch tabs, short tab names), My Gear, Journal, Settings (Easy / Standard swimming), Dev tools (testing builds).
// Upgrade boxes are green when you can buy them, grey when you cannot, gold when maxed. Every sub page has the same Back button, top right.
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
    float ResumeHoldSeconds = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float HubHoldSeconds = 0.6f;

    // Longest, so the game isn't closed by brushing past it
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "0.0", Units = "s"))
    float ExitHoldSeconds = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu", meta = (ClampMin = "20.0", Units = "cm"))
    float Width = 44.f;

    UFUNCTION(BlueprintCallable, Category = "Menu")
    void Close();

protected:
    virtual void BeginPlay() override;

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

    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> ColorMaterial;
};

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DiveSiteBoard.generated.h"

class USceneComponent;
class UStaticMesh;
class UMaterialInterface;
class UTexture2D;
class UHandTouchPad;
class UWorld;

// One dive site as the hub's board shows it
USTRUCT(BlueprintType)
struct FDiveSiteInfo
{
    GENERATED_BODY()

    // Short id shown before the name, and used by the console (Dive.Go A)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Site")
    FString Letter;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Site")
    FString Name;

    // One short line under the name, e.g. "Beginner - shore dive"
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Site")
    FString Tagline;

    // Wrapped automatically to the board's WrapChars; blank lines are kept
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Site", meta = (MultiLine = true))
    FString Description;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Site")
    TObjectPtr<UTexture2D> Picture = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Site")
    TSoftObjectPtr<UWorld> Level;
};

// The hub's dive-site board: a map of the bay at the top, then one panel per site with its picture,
// name and information, and a DIVE button. Hold a hand on a DIVE button (about a second) to load that site.
//
// Place it on the ground in the hub (its origin is the bottom centre) with the arrow (+X) pointing
// at where visitors stand, about 60-80 cm away so the buttons are in reach.
// The panels are built in the editor too, so you see the layout while placing it.
UCLASS()
class WATERBASIC_API ADiveSiteBoard : public AActor
{
    GENERATED_BODY()

public:
    ADiveSiteBoard();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneComponent> Root;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Sites")
    TArray<FDiveSiteInfo> Sites;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Sites")
    FString Title = TEXT("CHOOSE YOUR DIVE SITE");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Sites")
    FString Instructions = TEXT("Hold your hand on a DIVE button to go there");

    // Map of the whole bay above the panels (empty = no map)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Sites")
    TObjectPtr<UTexture2D> OverviewPicture = nullptr;

    // ---- Look ----

    // Unlit, with a Texture Sample Parameter 2D named PictureParameter going into Emissive
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look")
    TObjectPtr<UMaterialInterface> PictureMaterial = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look")
    FName PictureParameter = TEXT("Picture");

    // Turns each picture to face +X. If pictures show sideways or mirrored, change the roll/yaw here.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look")
    FRotator PictureRotation = FRotator(-90.f, 0.f, 0.f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (ClampMin = "1", ClampMax = "6"))
    int32 Columns = 2;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (ClampMin = "40.0", Units = "cm"))
    float PanelWidth = 70.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (ClampMin = "40.0", Units = "cm"))
    float PanelHeight = 58.f;

    // Height of the lowest panel's bottom edge above the actor's origin
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (Units = "cm"))
    float BottomHeight = 75.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (ClampMin = "1.0", Units = "cm"))
    float DescriptionTextSize = 2.4f;

    // Description line length, in characters
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (ClampMin = "10", ClampMax = "80"))
    int32 WrapChars = 26;

    // How long a hand has to stay on DIVE
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Board Look", meta = (ClampMin = "0.0", Units = "s"))
    float HoldSeconds = 1.f;

    // ---- Use ----

    // Builds the board again from the settings above (the editor does this on every change)
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "Dive Sites")
    void Rebuild();

    // Loads Sites[SiteIndex]
    UFUNCTION(BlueprintCallable, Category = "Dive Sites")
    bool DiveTo(int32 SiteIndex);

    // Index of the site with this letter (or name), INDEX_NONE if none
    UFUNCTION(BlueprintPure, Category = "Dive Sites")
    int32 FindSiteIndex(const FString& LetterOrName) const;

    virtual void OnConstruction(const FTransform& Transform) override;

protected:
    virtual void BeginPlay() override;

private:
    UFUNCTION()
    void HandlePadPressed(UHandTouchPad* Pad);

    void BuildPanel(int32 Index, const FVector& Centre);

    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

    UPROPERTY()
    TObjectPtr<UStaticMesh> PlaneMesh;

    // The engine's BasicShapeMaterial (has a "Color" parameter) for the panel boxes
    UPROPERTY()
    TObjectPtr<UMaterialInterface> ColorMaterial;
};

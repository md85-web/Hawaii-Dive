#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DiveSubsystem.h"
#include "PhotoJournalSubsystem.h"
#include "DiveBoard.generated.h"

class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

// The dive board (EX 18): a floating panel you place at the dive start point, in any level.
// Shows the dive in progress, the last dive's results, the field guide, and each species' best photo.
//
// Faces +X: place it so the arrow points at where the diver floats. Event-driven: it redraws when a
// photo is taken, a dive starts/ends, or the state changes. No Tick.
UCLASS()
class WATERBASIC_API ADiveBoard : public AActor
{
    GENERATED_BODY()

public:
    ADiveBoard();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<USceneComponent> Root;

    // Dark panel behind the text (a thin box). Give it any material.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UStaticMeshComponent> Backing;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UTextRenderComponent> TitleText;

    // Dive in progress / last dive results / lifetime totals
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UTextRenderComponent> StatusText;

    // The field guide list
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
    TObjectPtr<UTextRenderComponent> GuideText;

    // ---- Photos ----

    // The same material as the camera's viewfinder works: unlit, a Texture Sample Parameter 2D into Emissive.
    // Empty = no thumbnails, just names.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board")
    TObjectPtr<UMaterialInterface> PhotoMaterial = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board")
    FName PhotoTextureParameter = TEXT("Viewfinder");

    // Thumbnail width (height follows 16:9)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board", meta = (ClampMin = "5.0", Units = "cm"))
    float ThumbnailWidth = 30.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board", meta = (ClampMin = "1", ClampMax = "6"))
    int32 ThumbnailColumns = 3;

    // At most this many species get a thumbnail slot
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board", meta = (ClampMin = "0", ClampMax = "24"))
    int32 MaxThumbnails = 9;

    // Turns each thumbnail plane to face +X. If photos show sideways or upside down, change the roll here.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board")
    FRotator ThumbnailRotation = FRotator(-90.f, 0.f, 0.f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board", meta = (ClampMin = "0.5", Units = "cm"))
    float TextSize = 4.5f;

    // ---- Dive timing for this level (overrides the dive loop's defaults) ----

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board|Timing")
    bool bOverrideDiveTiming = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board|Timing", meta = (ClampMin = "0.0", Units = "s", EditCondition = "bOverrideDiveTiming"))
    float SurfaceToEndSeconds = 3.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dive Board|Timing", meta = (ClampMin = "0.0", Units = "s", EditCondition = "bOverrideDiveTiming"))
    float MinDiveSeconds = 10.f;

    // Redraw everything now
    UFUNCTION(BlueprintCallable, Category = "Dive Board")
    void Refresh();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UFUNCTION()
    void HandleDiveEnded(const FDiveSummary& Summary);

    UFUNCTION()
    void HandleGoalsChanged();

    UFUNCTION()
    void HandleDiveStateChanged(EDiveState NewState);

    UFUNCTION()
    void HandlePhotoRecorded(const FPhotoResult& Result);

    // Makes sure there are Count thumbnail planes + labels, laid out in a grid
    void EnsureThumbnails(int32 Count);

    FString BuildStatusText() const;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> Thumbnails;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInstanceDynamic>> ThumbnailMaterials;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UTextRenderComponent>> ThumbnailLabels;

    UPROPERTY()
    TObjectPtr<UStaticMesh> PlaneMesh;

    TWeakObjectPtr<UPhotoJournalSubsystem> Journal;
    FTimerHandle DeferredRefresh;
};

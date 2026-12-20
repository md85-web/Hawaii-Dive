#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "InputCoreTypes.h"
#include "PhotoJournalSubsystem.h"
#include "PhotoCameraComponent.generated.h"

class AFishBase;
class UTextRenderComponent;
class UPhotoCameraSettings;

// Fired on every real shutter press (a scored shot, an empty frame, or out of film; not during the cooldown)
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnShutter, const FPhotoResult&, Result);

// The lens of the underwater camera (APhotoCamera, the object the swimmer grabs).
// TakePhoto() looks down this component's +X, finds the fish inside the field-of-view cone and in range,
// drops the ones hidden behind rocks or coral, scores the rest and keeps the best one as the photo's subject.
//
//   Points = BasePhotoValue x rarity multiplier x centering x framing x calm   (+ discovery bonus)
//
// Event-driven: the shutter does the work. The component only ticks while its result text is showing
// or the debug cone is on.
//
// Console: Photo.Snap takes a photo from the player's view (no headset needed), Photo.Reload refills film,
//          Photo.Score / Photo.Guide / Photo.NewDive / Photo.Reset (see UPhotoJournalSubsystem).
UCLASS(ClassGroup = (Swim), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UPhotoCameraComponent : public USceneComponent
{
    GENERATED_BODY()

public:
    UPhotoCameraComponent();

    // FOV, range, film, sounds and viewfinder. Empty = the PhotoCameraSettings class defaults.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Photo")
    TObjectPtr<UPhotoCameraSettings> Settings;

    // Never null: Settings, or the class defaults
    const UPhotoCameraSettings* GetSettings() const;

    // Call before BeginPlay (the pawn does this when it spawns the camera)
    void SetSettings(UPhotoCameraSettings* InSettings);

    // ---- Scoring (EX 17 territory, kept here next to the in-frame test) ----

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0.0"))
    float CommonMultiplier = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0.0"))
    float UncommonMultiplier = 2.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0.0"))
    float RareMultiplier = 4.f;

    // Centering factor for a fish right at the edge of the frame (1 at the centre)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float EdgeCentering = 0.3f;

    // How much of the frame (fish radius / frame half-width) counts as a full-marks shot.
    // Smaller in frame than this scales down; overflowing the frame (> 1) also loses points.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0.01", ClampMax = "1.0"))
    float IdealFrameFill = 0.25f;

    // Lowest framing factor, so a tiny distant fish is worth a little rather than nothing
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float MinFraming = 0.1f;

    // Multiplier for photographing a fish that is NOT fleeing. Rewards slow, calm approaches.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "1.0"))
    float CalmBonus = 1.5f;

    // Extra points for the first photo of a species
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring", meta = (ClampMin = "0"))
    int32 DiscoveryBonus = 50;

    // ---- Bonus multipliers ----

    // Depth: the subject's depth at which the bonus tops out, and the most it adds (1.0 = up to x2 at that depth)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Depth", meta = (ClampMin = "100.0", Units = "cm"))
    float DepthForMaxBonusCm = 1800.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Depth", meta = (ClampMin = "0.0"))
    float MaxDepthBonus = 1.f;

    // Group: each extra visible fish adds this much (up to MaxExtraFish of them) ...
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Group", meta = (ClampMin = "0.0"))
    float ExtraFishBonus = 0.10f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Group", meta = (ClampMin = "0"))
    int32 MaxExtraFish = 5;

    // ... and each extra DIFFERENT species adds this much (up to MaxExtraSpecies of them)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Group", meta = (ClampMin = "0.0"))
    float ExtraSpeciesBonus = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Group", meta = (ClampMin = "0"))
    int32 MaxExtraSpecies = 3;

    // Scenery: the most each kind of reef adds when it fills the frame (SceneryFullHits samples out of 13)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "0.0"))
    float CoralBonus = 0.30f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "0.0"))
    float RockBonus = 0.20f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "0.0"))
    float AlgaeBonus = 0.10f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "1"))
    int32 SceneryFullHits = 4;

    // How far the scenery samples reach
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "100.0", Units = "cm"))
    float SceneryRange = 2500.f;

    // A shot with no fish but plenty of reef: points per full kind of scenery (coral / rock / algae), before depth
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "0"))
    int32 SceneryOnlyCoralPoints = 8;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "0"))
    int32 SceneryOnlyRockPoints = 5;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Scoring|Scenery", meta = (ClampMin = "0"))
    int32 SceneryOnlyAlgaePoints = 3;

    // ---- Feedback ----

    // Which controller buzzes when the shutter fires (APhotoCamera sets it to the hand holding it)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Feedback")
    EControllerHand HapticHand = EControllerHand::Right;

    // How long the "+45 Manini" text floats above the camera
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Feedback", meta = (ClampMin = "0.1", Units = "s"))
    float FeedbackSeconds = 2.f;

    // Where the text sits, relative to this component
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Feedback")
    FVector FeedbackOffset = FVector(0.f, 0.f, 15.f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Photo|Feedback", meta = (ClampMin = "0.5", Units = "cm"))
    float FeedbackTextSize = 3.f;

    // Fired on every real shutter press. The viewfinder freezes on the shot, UI and sounds can hook in here.
    UPROPERTY(BlueprintAssignable, Category = "Photo")
    FOnShutter OnShutter;

    // Takes a photo along this component's +X. Scores it, records it and shows feedback.
    UFUNCTION(BlueprintCallable, Category = "Photo")
    FPhotoResult TakePhoto();

    // Same, from any point and direction (Photo.Snap uses the player's view)
    UFUNCTION(BlueprintCallable, Category = "Photo")
    FPhotoResult TakePhotoFrom(const FVector& ViewLocation, const FVector& ViewDirection);

    // Same, with the frame's width given as a full horizontal angle instead of the settings FOV.
    // The frame finder uses this: the shot is what the wire frame covers from the diver's eye.
    UFUNCTION(BlueprintCallable, Category = "Photo")
    FPhotoResult TakePhotoFromWithFov(const FVector& ViewLocation, const FVector& ViewDirection, float FovDeg);

    UFUNCTION(BlueprintPure, Category = "Photo")
    bool IsReady() const;

    // Shots left, or -1 when film is unlimited
    UFUNCTION(BlueprintPure, Category = "Photo")
    int32 GetFilmRemaining() const;

    // Back to a full roll
    UFUNCTION(BlueprintCallable, Category = "Photo")
    void ReloadFilm();

    // The aiming cone (drawn while Swim.Debug is on). APhotoCamera shows it only while held.
    UFUNCTION(BlueprintCallable, Category = "Photo")
    void SetShowDebugCone(bool bShow);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    // Scores one fish that is already known to be in frame. Excludes the discovery bonus.
    float ScoreFish(const AFishBase* Fish, const FVector& ViewLocation, const FVector& ViewDirection,
                    float& OutCentering, float& OutFraming, float& OutCalm) const;

    float GetRarityMultiplier(const AFishBase* Fish) const;

    // Depth below the surface at a point, in cm (zone query, like the depth meter)
    float GetDepthAt(const FVector& Location) const;

    // Fires a fan of rays through the frame and counts hits on coral, rock and algae meshes
    void SampleScenery(const FVector& ViewLocation, const FVector& Dir, float FovDeg, float Range,
                       int32& OutCoral, int32& OutRock, int32& OutAlgae) const;

    // Nothing solid (landscape, rock, coral) between the lens and the fish
    bool HasLineOfSight(const FVector& From, const AFishBase* Fish) const;

    // Cave flora, fauna and creatures in frame: worth points once per kind (deeper pays more)
    bool ScoreCaveLife(const FVector& ViewLocation, const FVector& Dir, FPhotoResult& Result) const;

    void ShowFeedback(const FPhotoResult& Result);
    void PlayHaptic(float Amplitude, float Seconds);
    void StopHaptic();

    // Tick only while there is something to update: the floating text, or the debug cone
    void RefreshTickState();

    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> FeedbackText;

    // FOV of the shot being scored (settings FOV, or the frame finder's)
    float ShotFovDeg = 40.f;

    bool bShowDebugCone = true;
    bool bFeedbackVisible = false;
    int32 FilmRemaining = 0;
    double LastPhotoTime = -1.0e9;
    double FeedbackHideTime = 0.0;
    FTimerHandle HapticTimer;
    FDelegateHandle DebugChangedHandle;
};

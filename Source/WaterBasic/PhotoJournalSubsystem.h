#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "FishSpeciesData.h"          // full type: weak/soft pointers and the field guide hold it
#include "PhotoJournalSaveGame.h"
#include "PhotoJournalSubsystem.generated.h"

class AFishBase;
class UTexture2D;
class UTextureRenderTarget2D;

// Everything one press of the shutter produced. Filled by UPhotoCameraComponent::TakePhoto.
USTRUCT(BlueprintType)
struct FPhotoResult
{
    GENERATED_BODY()

    // False when nothing scorable was in frame (or the shutter was still cooling down)
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bHasSubject = false;

    // True when the shutter was pressed during the cooldown; nothing else is filled in
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bTooSoon = false;

    // True when the shutter was pressed with no film left; nothing was photographed
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bOutOfFilm = false;

    // Shots left after this one, or -1 when film is unlimited
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 FilmRemaining = -1;

    // The fish the photo is "of": the best-scoring visible fish in frame
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    TObjectPtr<AFishBase> Subject = nullptr;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    TObjectPtr<UFishSpeciesData> Species = nullptr;

    // Total points awarded, discovery bonus included
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 Points = 0;

    // First photo of this species ever (the journal is saved, so this means across play sessions)
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bNewSpecies = false;

    // Beat this species' best score (always true for a new species). The camera saves the image when set.
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bNewBest = false;

    // The quality factors behind Points (each 0-1, except Calm which is 1 or the calm bonus)
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float Centering = 0.f;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float Framing = 0.f;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float Calm = 1.f;

    // Fish inside the cone and in range, and how many of those were hidden behind something
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 FishInFrame = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 FishBlocked = 0;

    // ---- Bonus multipliers (all 1 when they do not apply). Points already include every one of them. ----

    // Deeper subject = worth more
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float DepthMultiplier = 1.f;

    // Several fish, and several different species, in one shot
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float GroupMultiplier = 1.f;

    // Coral, rock and algae in the frame
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float SceneryMultiplier = 1.f;

    // Photographing a hostile fish
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float DangerMultiplier = 1.f;

    // Less than 1 when this species (or this very fish) has been photographed a lot lately
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    float RepeatMultiplier = 1.f;

    // Visible fish (line of sight) and how many different species among them
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 FishVisible = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 SpeciesVisible = 0;

    // Scenery samples (out of SceneryRays) that landed on each kind of reef
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 CoralHits = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 RockHits = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    int32 AlgaeHits = 0;

    // No fish in frame, but the reef itself was worth something. bHasSubject stays false; Points is set.
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bSceneryOnly = false;

    // Cave life (decor flora/fauna, cave creatures) photographed: its name, and whether it was the first photo of it
    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    FString CaveLabel;

    UPROPERTY(BlueprintReadOnly, Category = "Photo")
    bool bCaveNew = false;
};

// One row of the field guide: every species in the game, found or not
USTRUCT(BlueprintType)
struct FFieldGuideEntry
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Journal")
    TObjectPtr<UFishSpeciesData> Species = nullptr;

    UPROPERTY(BlueprintReadOnly, Category = "Journal")
    bool bDiscovered = false;

    UPROPERTY(BlueprintReadOnly, Category = "Journal")
    int32 BestScore = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Journal")
    int32 PhotoCount = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Journal")
    FDateTime FirstPhotographed;

    // Empty until a photo of this species has been saved. Load it with LoadBestPhoto.
    UPROPERTY(BlueprintReadOnly, Category = "Journal")
    FString BestPhotoFile;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnJournalPhoto, const FPhotoResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSpeciesDiscovered, UFishSpeciesData*, Species);

// The photo journal (EX 17): score, saving and the field guide.
//
// A GAME INSTANCE subsystem, not a world one: it lives for the whole run of the game, so the score and
// discoveries survive level changes, and it loads/saves the "PhotoJournal" save slot.
//
//   Lifetime score   saved; every photo ever
//   Dive score       this dive only (ResetDive, for EX 18's dive loop); not saved
//   Species records  best score, photo count, first photographed, best photo PNG
//   Recent photos    the last MaxRecentPhotos shots
//
// The camera works out what a photo is worth; this keeps the record and tells listeners.
// Console: Photo.Score, Photo.Guide, Photo.NewDive, Photo.Reset (wipes the save and photos).
UCLASS()
class WATERBASIC_API UPhotoJournalSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    // Finds the journal from anything in a world (an actor, a component). Null outside a game.
    static UPhotoJournalSubsystem* Get(const UObject* WorldContext);

    // ---- Recording (called by the camera) ----

    // Adds the photo's points, updates the species record, fills in Result.bNewBest, saves in the background
    void RecordPhoto(FPhotoResult& Result);

    // Writes the image as this species' best photo (PNG in Saved/PhotoJournal). Called by the camera
    // when Result.bNewBest is set. Reads the image back from the GPU: a short hitch, so only on new bests.
    void SaveBestPhoto(const UFishSpeciesData* Species, UTextureRenderTarget2D* Image);

    // ---- Repeat photos ----
    // Each species builds "fatigue" with every photo (it fades by 1 every RepeatRecoverySeconds). The first
    // FreePhotos shots count in full, then the value falls (x0.69, 0.53, 0.43 ...) down to MinRepeatMultiplier.
    // Shooting the very same fish again within SameFishSeconds halves it again. Different fish and
    // different species always score fresh, so variety pays and farming one fish does not.
    float GetRepeatMultiplier(const AFishBase* Fish) const;
    void NoteRepeat(const AFishBase* Fish, float FatigueGain = 1.f);
    // Reef-only shots: the same spot (within 20 m) photographed again in the last 5 minutes is worth less
    float GetSceneryRepeatMultiplier(const FVector& Where) const;
    void NoteScenery(const FVector& Where);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Journal|Repeats")
    float FreePhotos = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Journal|Repeats")
    float RepeatFalloff = 0.45f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Journal|Repeats")
    float MinRepeatMultiplier = 0.15f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Journal|Repeats", meta = (Units = "s"))
    float RepeatRecoverySeconds = 90.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Journal|Repeats", meta = (Units = "s"))
    float SameFishSeconds = 240.f;

    // Bonus points not tied to a photo (Photo Safari goals). Counts toward dive and lifetime score.
    void AddBonus(int32 Points, const FString& Reason);

    // A Photo Safari goal was finished: counts it and saves
    void NoteGoalCompleted();

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetGoalsCompleted() const { return GoalsCompleted; }

    // ---- Queries ----

    UFUNCTION(BlueprintPure, Category = "Journal")
    bool IsDiscovered(const UFishSpeciesData* Species) const;

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetBestScore(const UFishSpeciesData* Species) const;

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetPhotoCount(const UFishSpeciesData* Species) const;

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetTotalScore() const { return TotalScore; }

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetDiveScore() const { return DiveScore; }

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetPhotosTaken() const { return PhotosTaken; }

    UFUNCTION(BlueprintPure, Category = "Journal")
    int32 GetDiscoveredCount() const { return Records.Num(); }

    UFUNCTION(BlueprintPure, Category = "Journal")
    TArray<FPhotoJournalEntry> GetRecentPhotos() const { return RecentPhotos; }

    // ---- Field guide ----

    // Every FishSpeciesData asset in the project, rarest last, each with what the journal knows about it
    UFUNCTION(BlueprintCallable, Category = "Journal")
    TArray<FFieldGuideEntry> GetFieldGuide();

    // How many species exist in total (for "2 / 3 found")
    UFUNCTION(BlueprintCallable, Category = "Journal")
    int32 GetSpeciesTotal();

    // This species' best photo as a texture for UI, or null if none. Loaded from disk once, then cached.
    UFUNCTION(BlueprintCallable, Category = "Journal")
    UTexture2D* LoadBestPhoto(const UFishSpeciesData* Species);

    // ---- Resetting ----

    // Start a new dive: the dive score goes back to 0 (the journal keeps everything else)
    UFUNCTION(BlueprintCallable, Category = "Journal")
    void ResetDive();

    // Forget everything: scores, discoveries, photos, and the save on disk
    UFUNCTION(BlueprintCallable, Category = "Journal")
    void ResetJournal();

    // ---- Events ----

    UPROPERTY(BlueprintAssignable, Category = "Journal")
    FOnJournalPhoto OnPhotoRecorded;

    UPROPERTY(BlueprintAssignable, Category = "Journal")
    FOnSpeciesDiscovered OnSpeciesDiscovered;

    // Console output
    void LogScore() const;
    void LogFieldGuide();

    static constexpr int32 MaxRecentPhotos = 100;

private:
    struct FFatigue { float Value = 0.f; double Time = 0.0; };
    TMap<TWeakObjectPtr<const UFishSpeciesData>, FFatigue> SpeciesFatigue;
    TMap<TWeakObjectPtr<const AFishBase>, double> FishLastPhoto;
    TArray<TPair<FVector, double>> SceneryShots;

    void LoadJournal();
    void SaveJournal(bool bAsync);
    UPhotoJournalSaveGame* MakeSaveObject() const;
    FString GetPhotoDirectory() const;

    // Found once from the asset registry
    void CacheAllSpecies();

    const FPhotoJournalSpeciesRecord* FindRecord(const UFishSpeciesData* Species) const;

    TMap<FSoftObjectPath, FPhotoJournalSpeciesRecord> Records;
    TArray<FPhotoJournalEntry> RecentPhotos;
    int32 TotalScore = 0;
    int32 DiveScore = 0;
    int32 PhotosTaken = 0;
    int32 GoalsCompleted = 0;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UFishSpeciesData>> AllSpecies;
    bool bSpeciesCached = false;

    UPROPERTY(Transient)
    TMap<FSoftObjectPath, TObjectPtr<UTexture2D>> PhotoCache;

    static const FString SlotName;
};

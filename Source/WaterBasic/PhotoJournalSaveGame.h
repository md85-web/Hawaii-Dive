#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "UObject/SoftObjectPath.h"
#include "PhotoJournalSaveGame.generated.h"

// Everything the journal knows about one species. Species are stored by asset path, so the save
// doesn't hold the asset itself and survives the asset being edited.
USTRUCT(BlueprintType)
struct FPhotoJournalSpeciesRecord
{
    GENERATED_BODY()

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    FSoftObjectPath Species;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    int32 BestScore = 0;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    int32 PhotoCount = 0;

    // Full path of the best photo's PNG, empty until one has been saved
    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    FString BestPhotoFile;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    FDateTime FirstPhotographed;
};

// One photo in the history log
USTRUCT(BlueprintType)
struct FPhotoJournalEntry
{
    GENERATED_BODY()

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    FSoftObjectPath Species;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    int32 Points = 0;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    bool bNewSpecies = false;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    float Centering = 0.f;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    float Framing = 0.f;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    float Calm = 1.f;

    UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Journal")
    FDateTime When;
};

// The photo journal on disk (slot "PhotoJournal"). Written by UPhotoJournalSubsystem.
UCLASS()
class WATERBASIC_API UPhotoJournalSaveGame : public USaveGame
{
    GENERATED_BODY()

public:
    // Bump when the layout changes, so an old save can be upgraded or ignored
    UPROPERTY(SaveGame)
    int32 Version = 1;

    UPROPERTY(SaveGame)
    int32 TotalScore = 0;

    UPROPERTY(SaveGame)
    int32 PhotosTaken = 0;

    // Photo Safari goals finished, ever (added after version 1; old saves load it as 0)
    UPROPERTY(SaveGame)
    int32 GoalsCompleted = 0;

    UPROPERTY(SaveGame)
    TArray<FPhotoJournalSpeciesRecord> SpeciesRecords;

    // Most recent photos, oldest first, capped by the subsystem
    UPROPERTY(SaveGame)
    TArray<FPhotoJournalEntry> RecentPhotos;
};

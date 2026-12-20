#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "FishSpeciesData.h"
#include "PhotoJournalSubsystem.h"
#include "DiveSubsystem.h"
#include "SafariSubsystem.generated.h"

UENUM(BlueprintType)
enum class ESafariGoalType : uint8
{
    PhotographSpecies,   // photograph one named species
    DistinctSpecies,     // photograph N different species this dive
    NewSpecies,          // photograph a species not yet in the field guide
    UncommonOrRarer,     // photograph an uncommon or rare species
    UnstartledShot,      // photograph a fish that has not been startled (calm bonus)
    FishInFrame,         // N fish in one photo
    ReachDepth           // dive deeper than Target cm
};

UENUM(BlueprintType)
enum class ESafariTier : uint8 { Easy, Medium, Hard };

// One goal of the current dive
USTRUCT(BlueprintType)
struct FSafariGoal
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    ESafariGoalType Type = ESafariGoalType::DistinctSpecies;

    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    ESafariTier Tier = ESafariTier::Easy;

    // Only for PhotographSpecies
    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    TObjectPtr<UFishSpeciesData> Species = nullptr;

    // How many (species, fish) or how deep (cm) for ReachDepth
    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    int32 Target = 1;

    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    int32 Progress = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    int32 Reward = 25;

    UPROPERTY(BlueprintReadOnly, Category = "Safari")
    bool bComplete = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSafariGoalCompleted, const FSafariGoal&, Goal);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSafariGoalsChanged);

// Photo Safari: three goals per dive (easy, medium, hard) that pay bonus points.
//
// Goals are rolled when a dive starts (UDiveSubsystem Ready -> Diving) from the species actually swimming in
// the level, so a goal is never impossible. Progress comes from photos (UPhotoJournalSubsystem::OnPhotoRecorded)
// and from the dive's max depth. Finished goals pay through UPhotoJournalSubsystem::AddBonus.
// After a dive ends the goals stay available to read until the next dive rolls new ones.
// Console: Safari.Status, Safari.Roll, Safari.Complete <index>.
UCLASS()
class WATERBASIC_API USafariSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    // Bonus per tier
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Safari")
    int32 EasyReward = 25;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Safari")
    int32 MediumReward = 60;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Safari")
    int32 HardReward = 120;

    // Depth goal, below the surface
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Safari", meta = (Units = "cm"))
    float DepthGoalCm = 500.f;

    UFUNCTION(BlueprintPure, Category = "Safari")
    const TArray<FSafariGoal>& GetGoals() const { return Goals; }

    UFUNCTION(BlueprintPure, Category = "Safari")
    int32 GetCompletedCount() const;

    // One line for the board and wrist, e.g. "[x] Photograph Honu - Green Sea Turtle  +25"
    UFUNCTION(BlueprintPure, Category = "Safari")
    FString FormatGoal(const FSafariGoal& Goal) const;

    // All goals as lines, or empty when none have been rolled
    UFUNCTION(BlueprintPure, Category = "Safari")
    FString BuildGoalsText() const;

    // Text of the goal finished most recently while it is still fresh (seconds), else empty
    UFUNCTION(BlueprintPure, Category = "Safari")
    FString GetRecentCompletionText(float WithinSeconds = 6.f) const;

    // Pick a fresh set of goals now (a new dive does this itself)
    UFUNCTION(BlueprintCallable, Category = "Safari")
    void RollGoals();

    // Finish goal Index now (testing)
    UFUNCTION(BlueprintCallable, Category = "Safari")
    void ForceComplete(int32 Index);

    UPROPERTY(BlueprintAssignable, Category = "Safari")
    FOnSafariGoalCompleted OnGoalCompleted;

    UPROPERTY(BlueprintAssignable, Category = "Safari")
    FOnSafariGoalsChanged OnGoalsChanged;

    void LogStatus() const;

private:
    UFUNCTION()
    void HandlePhotoRecorded(const FPhotoResult& Result);

    UFUNCTION()
    void HandleDiveStateChanged(EDiveState NewState);

    void Complete(FSafariGoal& Goal);
    FSafariGoal MakeGoal(ESafariGoalType Type, ESafariTier Tier, UFishSpeciesData* Species, int32 Target) const;
    int32 RewardFor(ESafariTier Tier) const;
    void CollectLevelSpecies(TArray<UFishSpeciesData*>& Out) const;

    UPROPERTY(Transient)
    TArray<FSafariGoal> Goals;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UFishSpeciesData>> DiveSpecies;

    TWeakObjectPtr<UPhotoJournalSubsystem> Journal;
    TWeakObjectPtr<UDiveSubsystem> Dive;

    EDiveState LastState = EDiveState::Ready;
    FString RecentText;
    double RecentTime = -1000.0;
};

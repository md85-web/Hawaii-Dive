#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "FishSpeciesData.h"
#include "PhotoJournalSubsystem.h"
#include "DiveSubsystem.generated.h"

class USwimMovementComponent;
class UPhotoJournalSubsystem;

UENUM(BlueprintType)
enum class EDiveState : uint8
{
    Ready,       // at the surface (or not in water yet): the next time you go under, a dive starts
    Diving,      // under water
    Surfacing    // back at the surface; the dive ends after SurfaceToEndSeconds unless you go under again
};

// What one dive produced. Shown on the wrist and the dive board when the dive ends.
USTRUCT(BlueprintType)
struct FDiveSummary
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    int32 DiveNumber = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    int32 Score = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    int32 Photos = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    float DurationSeconds = 0.f;

    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    float MaxDepthCm = 0.f;

    // Species photographed for the first time ever on this dive
    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    TArray<TObjectPtr<UFishSpeciesData>> NewSpecies;

    // Every species photographed on this dive
    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    TArray<TObjectPtr<UFishSpeciesData>> SpeciesPhotographed;

    // The single best photo of the dive
    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    TObjectPtr<UFishSpeciesData> BestShotSpecies = nullptr;

    UPROPERTY(BlueprintReadOnly, Category = "Dive")
    int32 BestShotPoints = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnDiveStateChanged, EDiveState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnDiveEnded, const FDiveSummary&, Summary);

// The capstone game loop (EX 18): swim down, photograph fish, come up, see how the dive went, go again.
//
// A world subsystem, so it exists in every level with no setup (the loop is level-agnostic).
// It watches the player's swim component:
//   Ready     -> goes under water            -> Diving     (dive score reset, film refilled)
//   Diving    -> back at the surface          -> Surfacing  (countdown starts)
//   Surfacing -> under again                  -> Diving     (countdown cancelled)
//   Surfacing -> SurfaceToEndSeconds pass     -> Ready      (dive summary, OnDiveEnded)
// No time or air limit: the diver decides when the dive is over by staying up.
//
// The score itself lives in the photo journal (EX 17); this only frames it into dives.
// Console: Dive.Status, Dive.End (end the current dive now, for desktop testing).
UCLASS()
class WATERBASIC_API UDiveSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    // ---- Tuning (ADiveBoard can override these per level) ----

    // Stay at the surface this long to end the dive
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dive", meta = (ClampMin = "0.0", Units = "s"))
    float SurfaceToEndSeconds = 3.f;

    // A dive shorter than this with no photos is treated as a dip and not reported
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dive", meta = (ClampMin = "0.0", Units = "s"))
    float MinDiveSeconds = 10.f;

    // ---- State ----

    UFUNCTION(BlueprintPure, Category = "Dive")
    EDiveState GetState() const { return State; }

    // 1 for the first dive of this play session. While Ready, the number of the last dive (0 = none yet).
    UFUNCTION(BlueprintPure, Category = "Dive")
    int32 GetDiveNumber() const { return DiveNumber; }

    UFUNCTION(BlueprintPure, Category = "Dive")
    float GetDiveSeconds() const;

    // Head depth below the surface right now (cm, 0 at or above it)
    UFUNCTION(BlueprintPure, Category = "Dive")
    float GetDepthCm() const { return DepthCm; }

    UFUNCTION(BlueprintPure, Category = "Dive")
    float GetMaxDepthCm() const { return MaxDepthCm; }

    // Seconds left before a surfacing dive ends (0 when not surfacing)
    UFUNCTION(BlueprintPure, Category = "Dive")
    float GetSurfaceCountdown() const { return State == EDiveState::Surfacing ? SurfaceTimer : 0.f; }

    UFUNCTION(BlueprintPure, Category = "Dive")
    int32 GetDivePhotos() const { return DivePhotos; }

    // This dive's score so far (from the photo journal)
    UFUNCTION(BlueprintPure, Category = "Dive")
    int32 GetDiveScore() const;

    UFUNCTION(BlueprintPure, Category = "Dive")
    bool HasLastDive() const { return bHasLastDive; }

    UFUNCTION(BlueprintPure, Category = "Dive")
    FDiveSummary GetLastDive() const { return LastDive; }

    // Ends the current dive now (what Dive.End does)
    UFUNCTION(BlueprintCallable, Category = "Dive")
    void EndDiveNow();

    // ---- Events ----

    UPROPERTY(BlueprintAssignable, Category = "Dive")
    FOnDiveStateChanged OnDiveStateChanged;

    UPROPERTY(BlueprintAssignable, Category = "Dive")
    FOnDiveEnded OnDiveEnded;

    void LogStatus() const;

private:
    void StartDive();
    void EndDive();
    void SetState(EDiveState NewState);

    // Is the player swimming under water, and how deep is their head? False if there is no player yet.
    bool QueryPlayer(bool& bOutInWater, float& OutDepthCm);

    UFUNCTION()
    void HandlePhotoRecorded(const FPhotoResult& Result);

    EDiveState State = EDiveState::Ready;
    int32 DiveNumber = 0;
    double DiveStartTime = 0.0;
    double DiveEndTime = 0.0;
    float SurfaceTimer = 0.f;
    float DepthCm = 0.f;
    float MaxDepthCm = 0.f;
    int32 DivePhotos = 0;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UFishSpeciesData>> DiveSpecies;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UFishSpeciesData>> DiveNewSpecies;

    UPROPERTY(Transient)
    TObjectPtr<UFishSpeciesData> DiveBestSpecies = nullptr;
    int32 DiveBestPoints = 0;

    UPROPERTY(Transient)
    FDiveSummary LastDive;
    bool bHasLastDive = false;

    TWeakObjectPtr<USwimMovementComponent> CachedSwim;
    TWeakObjectPtr<UPhotoJournalSubsystem> Journal;
};

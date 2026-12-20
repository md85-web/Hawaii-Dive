#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "FishRegistrySubsystem.generated.h"

class AFishBase;
class UFishSpeciesData;

// Tracks every live fish, the same way UZoneSubsystem tracks zones.
// EX 15 schooling asks it for neighbours; EX 17 photo scoring asks it what is in frame.
// It also tracks the player's view (headset) position and velocity ONCE per frame, so 100 fish
// checking "is the diver rushing me?" share one calculation instead of each doing their own.
UCLASS()
class WATERBASIC_API UFishRegistrySubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    // Only create for game worlds (PIE / standalone), not editor or preview worlds
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    // Player's view (camera / headset) position, and its smoothed velocity in cm/s. The velocity includes
    // swimming AND real head movement, so lunging toward a fish in VR counts as rushing it.
    UFUNCTION(BlueprintPure, Category = "Fish")
    bool HasPlayerView() const { return bHasPlayerView; }

    UFUNCTION(BlueprintPure, Category = "Fish")
    FVector GetPlayerViewLocation() const { return PlayerViewLocation; }

    // A hostile fish that is warning or charging calls this every tick; the wrist display shows it while it is recent
    void ReportThreat(const FString& FishName);
    bool HasRecentThreat(float WithinSeconds = 0.6f) const;
    FString GetThreatName() const { return ThreatName; }

    UFUNCTION(BlueprintPure, Category = "Fish")
    FVector GetPlayerViewVelocity() const { return PlayerViewVelocity; }

    void RegisterFish(AFishBase* Fish);
    void UnregisterFish(AFishBase* Fish);

    // Every live fish within Radius (cm) of Location. Out is cleared first.
    UFUNCTION(BlueprintCallable, Category = "Fish")
    void GetFishNear(const FVector& Location, float Radius, TArray<AFishBase*>& OutFish) const;

    // Every live fish using this species asset. Out is cleared first.
    UFUNCTION(BlueprintCallable, Category = "Fish")
    void GetFishBySpecies(const UFishSpeciesData* Species, TArray<AFishBase*>& OutFish) const;

    // Every live fish. Out is cleared first.
    void GetAllFish(TArray<AFishBase*>& OutFish) const;

    // Live fish only (stale entries are not counted)
    UFUNCTION(BlueprintPure, Category = "Fish")
    int32 GetFishCount() const;

    // Writes counts per species and any stale entries to the Output Log (console: Fish.List)
    void LogFish() const;

private:
    // Weak so a destroyed fish can never leave a dangling pointer behind
    TArray<TWeakObjectPtr<AFishBase>> Fish;

    bool bHasPlayerView = false;
    FVector PlayerViewLocation = FVector::ZeroVector;
    FVector PlayerViewVelocity = FVector::ZeroVector;

private:
    double ThreatTime = -1000.0;
    FString ThreatName;
};

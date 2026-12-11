#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DiveTravel.generated.h"

class UWorld;

// Project Settings > Game > Dive Travel: where "Return to Hub" goes, and how long the fade to black is.
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Dive Travel"))
class WATERBASIC_API UDiveTravelSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UDiveTravelSettings();

    virtual FName GetCategoryName() const override { return TEXT("Game"); }

    // The on-land hub every visitor starts from and returns to
    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Travel")
    TSoftObjectPtr<UWorld> HubLevel;

    // Fade to black before a level loads (0 = cut straight to the new level)
    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Travel", meta = (ClampMin = "0.0", ClampMax = "3.0", Units = "s"))
    float FadeSeconds = 0.5f;
};

// Moving between the hub and the dive sites, and leaving the game.
// Used by the hub's site board (ADiveSiteBoard) and the in-game menu (ADiveMenu).
// Console (while playing): Dive.Go A|B|C|D|Hub|<level path>, Dive.Quit
UCLASS()
class WATERBASIC_API UDiveTravelLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    // Fades to black, then opens Level. False if the level is empty or a trip is already under way.
    UFUNCTION(BlueprintCallable, Category = "Dive Travel", meta = (WorldContext = "WorldContext"))
    static bool TravelToLevel(const UObject* WorldContext, TSoftObjectPtr<UWorld> Level);

    // TravelToLevel(the hub from Project Settings > Game > Dive Travel)
    UFUNCTION(BlueprintCallable, Category = "Dive Travel", meta = (WorldContext = "WorldContext"))
    static bool ReturnToHub(const UObject* WorldContext);

    // Closes the game (on the Quest: back to the Quest home). In PIE: stops playing.
    UFUNCTION(BlueprintCallable, Category = "Dive Travel", meta = (WorldContext = "WorldContext"))
    static void QuitGame(const UObject* WorldContext);

    // True when the level being played is the hub
    UFUNCTION(BlueprintPure, Category = "Dive Travel", meta = (WorldContext = "WorldContext"))
    static bool IsInHub(const UObject* WorldContext);

    // True between a TravelToLevel call and the new level loading
    UFUNCTION(BlueprintPure, Category = "Dive Travel", meta = (WorldContext = "WorldContext"))
    static bool IsTraveling(const UObject* WorldContext);
};

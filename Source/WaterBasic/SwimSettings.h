#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "SwimSettings.generated.h"

// Player-facing swimming options. Kept in GameUserSettings.ini, changed from the in-game menu (Settings page).
// "Advanced swimming" is the master switch; the rest only matter while it is on.
UCLASS(Config = GameUserSettings)
class WATERBASIC_API USwimSettings : public UObject
{
    GENERATED_BODY()

public:
    static USwimSettings* Get() { return GetMutableDefault<USwimSettings>(); }

    // Master: free pitch, roll and drift. Off = upright swimming with snap turns, like the first version.
    UPROPERTY(Config) bool bAdvancedSwimming = true;
    // Right stick left/right turns you smoothly in the water (otherwise snap turns)
    UPROPERTY(Config) bool bStickYaw = true;
    // Right stick up/down tips you head-down / head-up, all the way to straight down or up
    UPROPERTY(Config) bool bStickPitch = true;
    // Turning, tipping and rolling carry on and coast to a stop instead of stopping with the stick
    UPROPERTY(Config) bool bRotationDrift = true;
    // One-sided arm strokes turn, tip and roll you
    UPROPERTY(Config) bool bStrokeTwist = true;

    // Water type: rough = darker, thicker water, big swell and a current (see UWaterAtmosphereSubsystem::bRoughWater)
    UPROPERTY(Config) bool bRoughWater = false;

    static constexpr int32 NumFlags = 6;
    static const TCHAR* FlagLabel(int32 Index);
    bool GetFlag(int32 Index) const;
    void ToggleFlag(int32 Index);

    // Effective values: a sub-option is only on while the master is on
    bool UseStickYaw() const { return bAdvancedSwimming && bStickYaw; }
    bool UseStickPitch() const { return bAdvancedSwimming && bStickPitch; }
    bool UseDrift() const { return bAdvancedSwimming && bRotationDrift; }
    bool UseStrokeTwist() const { return bAdvancedSwimming && bStrokeTwist; }
};

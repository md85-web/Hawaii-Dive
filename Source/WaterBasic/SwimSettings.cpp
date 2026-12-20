#include "SwimSettings.h"
#include "WaterAtmosphereSubsystem.h"

const TCHAR* USwimSettings::FlagLabel(int32 Index)
{
    switch (Index)
    {
    case 0: return TEXT("Advanced swimming");
    case 1: return TEXT("Stick turns you");
    case 2: return TEXT("Stick tips you");
    case 3: return TEXT("Drift after turns");
    case 4: return TEXT("Arm strokes steer");
    case 5: return TEXT("Rough water");
    default: return TEXT("");
    }
}

bool USwimSettings::GetFlag(int32 Index) const
{
    switch (Index)
    {
    case 0: return bAdvancedSwimming;
    case 1: return bStickYaw;
    case 2: return bStickPitch;
    case 3: return bRotationDrift;
    case 4: return bStrokeTwist;
    case 5: return bRoughWater;
    default: return false;
    }
}

void USwimSettings::ToggleFlag(int32 Index)
{
    switch (Index)
    {
    case 0: bAdvancedSwimming = !bAdvancedSwimming; break;
    case 1: bStickYaw = !bStickYaw; break;
    case 2: bStickPitch = !bStickPitch; break;
    case 3: bRotationDrift = !bRotationDrift; break;
    case 4: bStrokeTwist = !bStrokeTwist; break;
    case 5: bRoughWater = !bRoughWater; UWaterAtmosphereSubsystem::bRoughWater = bRoughWater; break;
    default: return;
    }
    SaveConfig();
}

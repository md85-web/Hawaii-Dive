#include "WaterAtmosphereSettings.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "WaterHabitatSettings.h"

UWaterAtmosphereSettings::UWaterAtmosphereSettings()
{
    // The assets the levels already use; DefaultGame.ini can override these
    Collection = TSoftObjectPtr<UMaterialParameterCollection>(
        FSoftObjectPath(TEXT("/Game/Materials/MPC_Underwater.MPC_Underwater")));
    PostProcessMaterial = TSoftObjectPtr<UMaterialInterface>(
        FSoftObjectPath(TEXT("/Game/Materials/M_UnderwaterPP.M_UnderwaterPP")));
}

const UWaterHabitatSettings* UWaterAtmosphereSettings::GetHabitatSettings()
{
    const UWaterAtmosphereSettings* Settings = GetDefault<UWaterAtmosphereSettings>();
    if (!Settings->HabitatSettings.IsNull())
    {
        // Small data asset; loaded once at level start (and kept alive by the subsystem)
        if (const UWaterHabitatSettings* Loaded = Settings->HabitatSettings.LoadSynchronous())
        {
            return Loaded;
        }
    }
    return GetDefault<UWaterHabitatSettings>();
}

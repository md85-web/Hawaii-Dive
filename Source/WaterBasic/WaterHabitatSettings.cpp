#include "WaterHabitatSettings.h"

namespace
{
    FWaterHabitatFog MakeFog(float Visibility, FColor TintSRGB = FColor::White, float Strength = 0.f)
    {
        FWaterHabitatFog Fog;
        Fog.VisibilityMultiplier = Visibility;
        Fog.Tint = FLinearColor(TintSRGB);
        Fog.TintStrength = Strength;
        return Fog;
    }
}

// Starting guesses from the fog plan, to be tuned in the headset
UWaterHabitatSettings::UWaterHabitatSettings()
{
    Habitats.Add(EFishHabitat::Coral,      MakeFog(1.0f));
    Habitats.Add(EFishHabitat::Turf,       MakeFog(0.9f));
    Habitats.Add(EFishHabitat::Artificial, MakeFog(0.9f));
    Habitats.Add(EFishHabitat::MacroAlgae, MakeFog(0.85f, FColor(0x5E, 0x8F, 0x5A), 0.5f));  // slight green
    Habitats.Add(EFishHabitat::Sand,       MakeFog(0.7f,  FColor(0x9F, 0xB7, 0xA8), 1.0f));  // stirred-up sand
    Habitats.Add(EFishHabitat::Mud,        MakeFog(0.4f,  FColor(0x5A, 0x61, 0x45), 1.0f));  // silt
    Habitats.Add(EFishHabitat::Unknown,    MakeFog(1.0f));
}

const FWaterHabitatFog& UWaterHabitatSettings::Get(EFishHabitat Habitat) const
{
    static const FWaterHabitatFog NoEffect;
    const FWaterHabitatFog* Found = Habitats.Find(Habitat);
    return Found ? *Found : NoEffect;
}

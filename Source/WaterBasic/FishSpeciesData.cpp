#include "FishSpeciesData.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "FishSpeciesData"

FString UFishSpeciesData::GetLabel() const
{
    return DisplayName.IsEmptyOrWhitespace() ? GetName() : DisplayName.ToString();
}

float UFishSpeciesData::GetRandomScale() const
{
    const float Lo = FMath::Min(MinScale, MaxScale);
    const float Hi = FMath::Max(MinScale, MaxScale);
    return FMath::FRandRange(Lo, Hi);
}

bool UFishSpeciesData::IsDepthPreferred(float DepthCm) const
{
    const float Lo = FMath::Min(PreferredDepthMin, PreferredDepthMax);
    const float Hi = FMath::Max(PreferredDepthMin, PreferredDepthMax);
    return DepthCm >= Lo && DepthCm <= Hi;
}

float UFishSpeciesData::GetHabitatWeight(EFishHabitat Habitat) const
{
    if (Habitats.Num() == 0)
    {
        return 1.f;     // generalist
    }

    float Weight = 0.f;
    for (const FFishHabitatPreference& Pref : Habitats)
    {
        if (Pref.Habitat == Habitat)
        {
            Weight += Pref.Weight;   // duplicates add up rather than silently overriding
        }
    }
    return Weight;
}

int32 UFishSpeciesData::GetRandomGroupSize() const
{
    const int32 Lo = FMath::Max(1, FMath::Min(GroupSizeMin, GroupSizeMax));
    const int32 Hi = FMath::Max(1, FMath::Max(GroupSizeMin, GroupSizeMax));
    return FMath::RandRange(Lo, Hi);    // inclusive at both ends
}

float UFishSpeciesData::GetAverageGroupSize() const
{
    const int32 Lo = FMath::Max(1, FMath::Min(GroupSizeMin, GroupSizeMax));
    const int32 Hi = FMath::Max(1, FMath::Max(GroupSizeMin, GroupSizeMax));
    return 0.5f * (Lo + Hi);     // RandRange is uniform and inclusive, so this is the true average
}

#if WITH_EDITOR
EDataValidationResult UFishSpeciesData::IsDataValid(FDataValidationContext& Context) const
{
    EDataValidationResult Result = Super::IsDataValid(Context);

    if (DisplayName.IsEmptyOrWhitespace())
    {
        Context.AddWarning(LOCTEXT("NoName", "No Display Name; labels and Fish.List will show the asset name."));
    }
    if (!Mesh)
    {
        Context.AddWarning(LOCTEXT("NoMesh", "No mesh assigned; fish of this species will be invisible."));
    }
    if (MinScale > MaxScale)
    {
        Context.AddError(LOCTEXT("ScaleOrder", "MinScale is larger than MaxScale."));
        Result = EDataValidationResult::Invalid;
    }
    if (PreferredDepthMin > PreferredDepthMax)
    {
        Context.AddError(LOCTEXT("DepthOrder", "PreferredDepthMin is larger than PreferredDepthMax."));
        Result = EDataValidationResult::Invalid;
    }
    if (GroupSizeMin > GroupSizeMax)
    {
        Context.AddError(LOCTEXT("GroupOrder", "GroupSizeMin is larger than GroupSizeMax."));
        Result = EDataValidationResult::Invalid;
    }
    if (SpawnWeight <= 0.f)
    {
        Context.AddWarning(LOCTEXT("NoSpawnWeight", "SpawnWeight is 0; spawners will never pick this species."));
    }

    bool bAnyHabitatWeight = Habitats.Num() == 0;
    TSet<EFishHabitat> Seen;
    for (const FFishHabitatPreference& Pref : Habitats)
    {
        bAnyHabitatWeight |= Pref.Weight > 0.f;
        bool bAlreadySeen = false;
        Seen.Add(Pref.Habitat, &bAlreadySeen);
        if (bAlreadySeen)
        {
            Context.AddWarning(LOCTEXT("DupHabitat", "The same habitat is listed more than once; their weights are added together."));
        }
    }
    if (!bAnyHabitatWeight)
    {
        Context.AddWarning(LOCTEXT("ZeroHabitats", "Every habitat weight is 0; this species can never spawn from habitat points."));
    }
    return Result;
}
#endif

#undef LOCTEXT_NAMESPACE

#include "FishSpeciesData.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "FishSpeciesData"

namespace
{
    // Design table: how each species treats the diver. Keyed by asset name. Rows only set the "temperament"
    // fields (shyness, hostility, danger bonus); size, speed, depth, rarity and spawn weights live in the assets.
    //
    // Reading the numbers: Wariness = a passive fish bolts if you approach faster than WarinessSpeed (cm/s)
    // inside that many cm, so rare fish need a slow, patient approach. Hostile fish warn (turn and creep) for
    // WarnSeconds, then charge; a bite costs BiteBreath seconds of air and shoves the diver away.
    struct FSpeciesTemperament
    {
        const TCHAR* AssetName;
        float WarinessDistance;
        float WarinessSpeed;
        EFishTemperament Temperament;
        float AggroRange;
        float LoseRange;
        float AggroDepthMin;
        float AggroDepthMax;
        float WarnSeconds;
        float ChargeFraction;
        float BiteBreath;
        float Knockback;
        float RetreatSeconds;
        float BiteCooldown;
        float DangerMultiplier;
    };

    constexpr EFishTemperament Pas = EFishTemperament::Passive;
    constexpr EFishTemperament Pat = EFishTemperament::Patrol;
    constexpr EFishTemperament Hun = EFishTemperament::Hunter;

    const FSpeciesTemperament GTable[] =
    {
        //  name                   wary  speed  kind  aggro  lose  dMin  dMax  warn  chg   bite  push  retr  cool  danger
        { TEXT("DA_Fish_Parrotfish"),   250.f, 45.f, Pas,   0.f,    0.f,   0.f, 0.f, 0.f,  0.f,  0.f,  0.f,  0.f,  0.f, 1.f },
        { TEXT("DA_Fish_PotterAngelfish"), 350.f, 30.f, Pas, 0.f,   0.f,   0.f, 0.f, 0.f,  0.f,  0.f,  0.f,  0.f,  0.f, 1.f },
        { TEXT("DA_Fish_Stingray"),     450.f, 25.f, Pas,   0.f,    0.f,   0.f, 0.f, 0.f,  0.f,  0.f,  0.f,  0.f,  0.f, 1.f },
        { TEXT("DA_Fish_Turtle"),       400.f, 25.f, Pas,   0.f,    0.f,   0.f, 0.f, 0.f,  0.f,  0.f,  0.f,  0.f,  0.f, 1.f },
        // Kaku patrols its patch of reef from a few metres down; a warning, then a quick charge
        { TEXT("DA_Fish_Barracuda"),      0.f,  0.f, Pat, 750.f, 1500.f, 150.f, 0.f, 1.6f, 0.80f, 6.f, 280.f, 4.f,  9.f, 1.8f },
        // Mano is a deep-water hunter: only goes for a diver below 8 m, wherever they swim, with a long warning
        { TEXT("DA_Fish_Shark"),          0.f,  0.f, Hun, 1100.f, 2200.f, 800.f, 0.f, 2.2f, 0.80f, 12.f, 420.f, 5.f, 14.f, 3.0f },
    };
}

void UFishSpeciesData::PostLoad()
{
    Super::PostLoad();
    const FString MyName = GetName();
    for (const FSpeciesTemperament& Row : GTable)
    {
        if (!MyName.Equals(Row.AssetName)) continue;
        WarinessDistance = Row.WarinessDistance;
        WarinessSpeed = Row.WarinessSpeed;
        Temperament = Row.Temperament;
        if (Row.Temperament != EFishTemperament::Passive)
        {
            AggroRange = Row.AggroRange;
            LoseInterestRange = Row.LoseRange;
            AggroDepthMin = Row.AggroDepthMin;
            AggroDepthMax = Row.AggroDepthMax;
            WarnSeconds = Row.WarnSeconds;
            ChargeSpeedFraction = Row.ChargeFraction;
            BiteBreathSeconds = Row.BiteBreath;
            BiteKnockback = Row.Knockback;
            RetreatSeconds = Row.RetreatSeconds;
            BiteCooldownSeconds = Row.BiteCooldown;
        }
        DangerPhotoMultiplier = Row.DangerMultiplier;
        break;
    }
}

FString UFishSpeciesData::GetLabel() const
{
    return DisplayName.IsEmptyOrWhitespace() ? GetName() : DisplayName.ToString();
}

FString UFishSpeciesData::GetFullLabel() const
{
    return HawaiianName.IsEmptyOrWhitespace()
        ? GetLabel()
        : FString::Printf(TEXT("%s - %s"), *HawaiianName.ToString(), *GetLabel());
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

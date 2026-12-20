#include "ProgressionSubsystem.h"
#include "PhotoJournalSubsystem.h"
#include "SupplyItems.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"
#include "Misc/Timespan.h"

DEFINE_LOG_CATEGORY_STATIC(LogProgression, Log, All);

const FString UProgressionSubsystem::SlotName = TEXT("Progression");

// Console: Progress.CostScale <x> multiplies every upgrade price (tuning the museum pacing without a rebuild; 1 = the design values)
static TAutoConsoleVariable<float> CVarProgressCostScale(TEXT("Progress.CostScale"), 1.f,
    TEXT("Multiplier on every skill tree price (see Saved/ClaudeScripts/redesign/skill_tree.md)"), ECVF_Default);

namespace
{
    // A prerequisite: the upgrade Node must be at Tier or higher before tier index FromTier (and later ones) of this upgrade can be bought
    struct FReq
    {
        EUpgrade Node;
        int32 Tier;
        int32 FromTier;
    };

    struct FNodeDef
    {
        const TCHAR* Id;
        EUpgradeBranch Branch;
        const TCHAR* Name;          // player-facing name
        const TCHAR* Kid;           // one-line description
        FLinearColor Icon;
        TArray<int32> Costs;        // cost of tier 1, 2, ...
        TArray<FString> Short;      // short tier labels ("Mk II")
        TArray<FString> Item;       // item name per tier ("Camera Mk II"); empty = the upgrade's name
        TArray<FString> Effect;     // what each tier does (plain wording)
        FReq A;
        FReq B;
    };

    constexpr EUpgrade NoNode = EUpgrade::Count;
    const FReq NoReq = { EUpgrade::Count, 0, 0 };

    const FLinearColor SwimGreen(0.1f, 0.75f, 0.35f);
    const FLinearColor BreathCyan(0.f, 0.55f, 0.75f);
    const FLinearColor CameraAmber(0.85f, 0.6f, 0.1f);
    const FLinearColor ExplorerPurple(0.55f, 0.3f, 0.9f);
    const FLinearColor GearOrange(0.9f, 0.4f, 0.15f);
    const FLinearColor CollectorPink(0.95f, 0.4f, 0.55f);

    // One row per EUpgrade, in enum order. Costs are photo points at Progress.CostScale 1. Designed for ~9 sessions of 8-12 minutes
    // for the whole tree (see skill_tree.md).
    const TArray<FNodeDef>& Defs()
    {
        static const TArray<FNodeDef> Table = {
            // SwimSpeed
            { TEXT("swim_speed"), EUpgradeBranch::Swim, TEXT("Strong Kicks"), TEXT("Faster, stronger swim strokes."), SwimGreen,
              { 100, 200, 320, 480, 680 }, { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V") }, {}, {}, NoReq, NoReq },
            // Film
            { TEXT("film"), EUpgradeBranch::Camera, TEXT("Film Roll"), TEXT("Carry more photos on every dive."), CameraAmber,
              { 100, 180, 280, 420, 600 }, { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V") }, {}, {}, NoReq, NoReq },
            // Breath
            { TEXT("breath"), EUpgradeBranch::Breath, TEXT("Deep Breath"), TEXT("Hold your breath longer underwater."), BreathCyan,
              { 120, 220, 350, 520, 740 }, { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V") }, {}, {}, NoReq, NoReq },
            // Camera
            { TEXT("camera"), EUpgradeBranch::Camera, TEXT("Camera Body"), TEXT("A better camera makes every photo worth more."), CameraAmber,
              { 180, 340, 560, 820, 1150 }, { TEXT("Mk II"), TEXT("Mk III"), TEXT("Mk IV"), TEXT("Mk V"), TEXT("Mk VI") },
              { TEXT("Camera Mk II"), TEXT("Camera Mk III"), TEXT("Mk IV Telephoto"), TEXT("Mk V Master"), TEXT("Mk VI Apex") },
              { TEXT("Photos worth 1.4x, quicker shutter"), TEXT("Photos worth 1.9x, sees farther"), TEXT("Photos worth 2.6x, rapid fire"),
                TEXT("Photos worth 3.5x, same fish keep scoring"), TEXT("Photos worth 4.6x, top lens") },
              { EUpgrade::Film, 2, 2 }, { EUpgrade::Film, 4, 4 } },
            // Fins
            { TEXT("fins"), EUpgradeBranch::Swim, TEXT("Power Fins"), TEXT("Each kick carries you farther. Fins change colour as they improve."), SwimGreen,
              { 160, 320, 600 }, { TEXT("II"), TEXT("Pro"), TEXT("Apex") }, { TEXT("Fins II"), TEXT("Fins Pro"), TEXT("Fins Apex") },
              { TEXT("Kicks 30% stronger"), TEXT("Kicks 60% stronger"), TEXT("Kicks twice as strong") }, NoReq, NoReq },
            // Suit
            { TEXT("suit"), EUpgradeBranch::Swim, TEXT("Hydro Suit"), TEXT("Less drag, so you glide farther."), SwimGreen,
              { 150, 300, 560 }, { TEXT("II"), TEXT("Pro"), TEXT("Armor") }, { TEXT("Suit II"), TEXT("Suit Pro"), TEXT("Armored Suit") },
              { TEXT("Glide farther (20% less drag)"), TEXT("Glide even farther (35% less drag)"), TEXT("Max glide, and bites cost half") },
              { EUpgrade::Fins, 2, 2 }, NoReq },
            // Scooter
            { TEXT("scooter"), EUpgradeBranch::Gear, TEXT("Dive Scooter"), TEXT("Hold the button for a fast boost across the reef."), GearOrange,
              { 320, 640, 1050 }, { TEXT("Scooter"), TEXT("II"), TEXT("Turbo") }, { TEXT("Dive Scooter"), TEXT("Scooter II"), TEXT("Scooter Turbo") },
              { TEXT("Pick it up, hold the trigger to boost"), TEXT("Bigger battery, faster, charges quicker"), TEXT("Huge battery and top speed") },
              { EUpgrade::Fins, 1, 0 }, { EUpgrade::Suit, 2, 2 } },
            // Rebreather
            { TEXT("rebreather"), EUpgradeBranch::Breath, TEXT("Quiet Rig"), TEXT("Less noise, so shy fish come closer."), BreathCyan,
              { 450, 900 }, { TEXT("Quiet"), TEXT("Pro") }, { TEXT("Rebreather"), TEXT("Rebreather Pro") },
              { TEXT("More air, and fish are less skittish"), TEXT("Much more air, and fish stay calmer") },
              { EUpgrade::Breath, 3, 0 }, NoReq },
            // Compass
            { TEXT("compass"), EUpgradeBranch::Explorer, TEXT("Fish Compass"), TEXT("A wrist arrow that points at a fish you have not photographed."), ExplorerPurple,
              { 200 }, { TEXT("Compass") }, { TEXT("Wrist Compass") },
              { TEXT("Arrow on your wrist points to a new fish nearby") }, NoReq, NoReq },
            // Tracker
            { TEXT("tracker"), EUpgradeBranch::Explorer, TEXT("Fish Tracker"), TEXT("Your compass sees farther and names every fish it finds."), ExplorerPurple,
              { 220, 480, 850 }, { TEXT("I"), TEXT("II"), TEXT("III") }, { TEXT("Tracker I"), TEXT("Tracker II"), TEXT("Tracker III") },
              { TEXT("Compass sees 100 m"), TEXT("Sees 250 m and names the fish"), TEXT("Sees the whole reef") },
              { EUpgrade::Compass, 1, 0 }, NoReq },
            // Tank
            { TEXT("tank"), EUpgradeBranch::Breath, TEXT("Air Tank"), TEXT("More air on your back for longer dives."), BreathCyan,
              { 200, 400, 700, 1100 }, { TEXT("Tank"), TEXT("12 L"), TEXT("15 L"), TEXT("Twin") }, { TEXT("Air Tank"), TEXT("12 L Bottle"), TEXT("15 L Bottle"), TEXT("Twin Bottles") },
              { TEXT("+2 minutes of air"), TEXT("+5 minutes of air"), TEXT("+8 minutes of air"), TEXT("+12 minutes of air") },
              { EUpgrade::Breath, 1, 0 }, NoReq },
            // QuickShutter
            { TEXT("quick_snap"), EUpgradeBranch::Camera, TEXT("Fast Shutter"), TEXT("Shorter wait between photos."), CameraAmber,
              { 150, 320, 600 }, { TEXT("I"), TEXT("II"), TEXT("III") }, {},
              { TEXT("15% faster between photos"), TEXT("30% faster between photos"), TEXT("45% faster between photos") },
              { EUpgrade::Camera, 1, 0 }, NoReq },
            // ZoomLens
            { TEXT("zoom_lens"), EUpgradeBranch::Camera, TEXT("Long Lens"), TEXT("Photograph fish that are far away."), CameraAmber,
              { 170, 340, 640 }, { TEXT("I"), TEXT("II"), TEXT("III") }, {},
              { TEXT("Photo range +20%"), TEXT("Photo range +40%"), TEXT("Photo range +60%") },
              { EUpgrade::Camera, 1, 0 }, NoReq },
            // FreshEyes
            { TEXT("fresh_eyes"), EUpgradeBranch::Camera, TEXT("Fresh Eyes"), TEXT("The same fish still scores well the next time."), CameraAmber,
              { 150, 300, 550 }, { TEXT("I"), TEXT("II"), TEXT("III") }, {},
              { TEXT("Repeat photos fade 15% slower"), TEXT("Repeat photos fade 30% slower"), TEXT("Repeat photos fade 45% slower") },
              { EUpgrade::Camera, 2, 0 }, NoReq },
            // LuckyLens
            { TEXT("lucky_lens"), EUpgradeBranch::Camera, TEXT("Bonus Lens"), TEXT("Adds extra points to every photo."), CameraAmber,
              { 220, 440, 800 }, { TEXT("I"), TEXT("II"), TEXT("III") }, {},
              { TEXT("All photos worth 10% more"), TEXT("All photos worth 20% more"), TEXT("All photos worth 35% more") },
              { EUpgrade::Camera, 2, 0 }, { EUpgrade::Camera, 4, 2 } },
            // Sneaky
            { TEXT("gentle_swimmer"), EUpgradeBranch::Explorer, TEXT("Low Profile"), TEXT("Move slowly and quietly so fish stay close."), ExplorerPurple,
              { 200, 400, 750 }, { TEXT("I"), TEXT("II"), TEXT("III") }, {},
              { TEXT("Fish stay 15% closer"), TEXT("Fish stay 30% closer"), TEXT("Fish stay 45% closer") },
              { EUpgrade::Compass, 1, 0 }, { EUpgrade::Tracker, 1, 2 } },
        };
        checkf(Table.Num() == static_cast<int32>(EUpgrade::Count), TEXT("Skill tree table out of step with EUpgrade"));
        return Table;
    }

    const FNodeDef& Def(EUpgrade U)
    {
        return Defs()[FMath::Clamp(static_cast<int32>(U), 0, static_cast<int32>(EUpgrade::Count) - 1)];
    }

    int32 CostAt(EUpgrade U, int32 TierIndex)
    {
        const FNodeDef& D = Def(U);
        if (!D.Costs.IsValidIndex(TierIndex)) return 0;
        const float Scale = FMath::Max(0.f, CVarProgressCostScale.GetValueOnAnyThread());
        // Round to the nearest 5 so prices stay tidy
        return FMath::Max(5, FMath::RoundToInt(D.Costs[TierIndex] * Scale / 5.f) * 5);
    }

    float Pick(const TCHAR* /*what*/, int32 Level, const TArray<float>& Values)
    {
        return Values[FMath::Clamp(Level, 0, Values.Num() - 1)];
    }

    // ---- Collector milestones ----
    struct FMilestoneDef
    {
        const TCHAR* Id;
        const TCHAR* Name;
        int32 Metric;      // 0 fish found, 1 photos taken, 2 Photo Safari goals finished
        int32 Target;
        int32 Reward;
    };

    constexpr float MilestoneScoreBonus = 0.02f;   // per claimed milestone

    const TArray<FMilestoneDef>& Milestones()
    {
        static const TArray<FMilestoneDef> Table = {
            { TEXT("fish_2"),    TEXT("First Sightings"),        0, 2,   50 },
            { TEXT("fish_5"),    TEXT("Keen Observer"),           0, 5,   100 },
            { TEXT("fish_10"),   TEXT("Reef Surveyor"),         0, 10,  200 },
            { TEXT("fish_15"),   TEXT("Reef Registry"),       0, 15,  300 },
            { TEXT("fish_25"),   TEXT("Fish Encyclopedia"),   0, 25,  500 },
            { TEXT("photo_10"),  TEXT("Steady Hands"),          1, 10,  40 },
            { TEXT("photo_30"),  TEXT("Frame Finder"),           1, 30,  80 },
            { TEXT("photo_75"),  TEXT("Seasoned Shooter"),          1, 75,  150 },
            { TEXT("photo_150"), TEXT("Gallery Maker"),       1, 150, 250 },
            { TEXT("photo_300"), TEXT("Museum Photographer"), 1, 300, 400 },
            { TEXT("goal_1"),    TEXT("First Mission"),       2, 1,   60 },
            { TEXT("goal_3"),    TEXT("Mission Regular"),        2, 3,   120 },
            { TEXT("goal_8"),    TEXT("Mission Master"),      2, 8,   200 },
            { TEXT("goal_15"),   TEXT("Safari Expert"),         2, 15,  300 },
            { TEXT("goal_30"),   TEXT("Safari Veteran"),       2, 30,  500 },
        };
        return Table;
    }

    // ---- Dive ranks ----
    struct FRankDef
    {
        const TCHAR* Title;
        int32 XP;
        FLinearColor Color;
    };

    const TArray<FRankDef>& Ranks()
    {
        static const TArray<FRankDef> Table = {
            { TEXT("Surface Swimmer"),      0,   FLinearColor(0.75f, 0.8f, 0.85f) },
            { TEXT("Snorkeler"),     25,  FLinearColor(1.f, 0.85f, 0.1f) },
            { TEXT("Novice Diver"),   70,  FLinearColor(1.f, 0.85f, 0.1f) },
            { TEXT("Reef Explorer"), 150, FLinearColor(0.2f, 0.5f, 1.f) },
            { TEXT("Coral Ranger"),  260, FLinearColor(0.2f, 0.5f, 1.f) },
            { TEXT("Deep Diver"),    400, FLinearColor(0.65f, 0.3f, 0.95f) },
            { TEXT("Dive Captain"),  600, FLinearColor(0.65f, 0.3f, 0.95f) },
            { TEXT("Master Diver"),    900, FLinearColor(1.f, 0.72f, 0.1f) },
        };
        return Table;
    }
}

int32 UProgressionSubsystem::GetMaxLevel(EUpgrade Upgrade)
{
    return Def(Upgrade).Costs.Num();
}

void UProgressionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    // The journal holds the lifetime score the balance is computed from
    Collection.InitializeDependency<UPhotoJournalSubsystem>();
    Load();
}

void UProgressionSubsystem::Deinitialize()
{
    Save();
    Super::Deinitialize();
}

UProgressionSubsystem* UProgressionSubsystem::Get(const UObject* WorldContext)
{
    const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
    const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
    return GI ? GI->GetSubsystem<UProgressionSubsystem>() : nullptr;
}

void UProgressionSubsystem::Load()
{
    Levels.Init(0, static_cast<int32>(EUpgrade::Count));
    PointsSpent = 0;
    UnlockedSites.Reset();
    CarrySlots.Init(NAME_None, SupplyItems::NumCarrySlots);
    Wearables.Reset();
    Unequipped.Reset();
    ClaimedMilestones.Reset();
    LastVisitDay = 0;
    VisitStreak = 0;
    TotalVisits = 0;
    if (!UGameplayStatics::DoesSaveGameExist(SlotName, 0)) return;
    if (const UProgressionSaveGame* S = Cast<UProgressionSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0)))
    {
        PointsSpent = FMath::Max(0, S->PointsSpent);
        UnlockedSites = S->UnlockedSites;
        Wearables = S->Wearables;
        Unequipped = S->Unequipped;
        ClaimedMilestones = S->ClaimedMilestones;     // empty in version 1 saves
        LastVisitDay = FMath::Max(0, S->LastVisitDay);
        VisitStreak = FMath::Max(0, S->VisitStreak);
        TotalVisits = FMath::Max(0, S->TotalVisits);
        for (int32 i = 0; i < CarrySlots.Num() && i < S->CarrySlots.Num(); ++i) CarrySlots[i] = S->CarrySlots[i];
        // Levels are indexed by EUpgrade. Version 1 saves are shorter: the new upgrades start at 0.
        for (int32 i = 0; i < Levels.Num() && i < S->Levels.Num(); ++i) Levels[i] = FMath::Clamp(S->Levels[i], 0, GetMaxLevel(static_cast<EUpgrade>(i)));
    }
}

void UProgressionSubsystem::Save()
{
    UProgressionSaveGame* S = Cast<UProgressionSaveGame>(UGameplayStatics::CreateSaveGameObject(UProgressionSaveGame::StaticClass()));
    if (!S) return;
    S->Version = 2;
    S->PointsSpent = PointsSpent;
    S->Levels = Levels;
    S->UnlockedSites = UnlockedSites;
    S->CarrySlots = CarrySlots;
    S->Wearables = Wearables;
    S->Unequipped = Unequipped;
    S->ClaimedMilestones = ClaimedMilestones;
    S->LastVisitDay = LastVisitDay;
    S->VisitStreak = VisitStreak;
    S->TotalVisits = TotalVisits;
    UGameplayStatics::AsyncSaveGameToSlot(S, SlotName, 0);
}

int32 UProgressionSubsystem::GetLevel(EUpgrade Upgrade) const
{
    const int32 i = static_cast<int32>(Upgrade);
    return Levels.IsValidIndex(i) ? Levels[i] : 0;
}

int32 UProgressionSubsystem::GetNextCost(EUpgrade Upgrade) const
{
    return CostAt(Upgrade, GetLevel(Upgrade));
}

int32 UProgressionSubsystem::GetLifetimePoints() const
{
    const UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this);
    return J ? J->GetTotalScore() : 0;
}

int32 UProgressionSubsystem::GetSiteUnlockPoints(const FString& Letter)
{
    // Sites are BOUGHT with points, in the order the bay is meant to be learned: the shallow tidepool reef (B) is free,
    // then the breakwater reef (D, about session 2), the spur-and-groove coral of Puhi Bay (C, about session 4-5),
    // and the deep sand channels off Carlsmith (A, about session 7-8). Sized against the skill tree prices (skill_tree.md).
    if (Letter.Equals(TEXT("D"), ESearchCase::IgnoreCase)) return 700;
    if (Letter.Equals(TEXT("C"), ESearchCase::IgnoreCase)) return 2000;
    if (Letter.Equals(TEXT("A"), ESearchCase::IgnoreCase)) return 4500;
    return 0;
}

bool UProgressionSubsystem::IsSiteUnlocked(const FString& Letter) const
{
    if (GetSiteUnlockPoints(Letter) <= 0) return true;
    for (const FString& L : UnlockedSites) if (L.Equals(Letter, ESearchCase::IgnoreCase)) return true;
    return false;
}

bool UProgressionSubsystem::CanBuySite(const FString& Letter) const
{
    return !IsSiteUnlocked(Letter) && GetBalance() >= GetSiteUnlockPoints(Letter);
}

bool UProgressionSubsystem::BuySite(const FString& Letter)
{
    if (!CanBuySite(Letter)) return false;
    PointsSpent += GetSiteUnlockPoints(Letter);
    UnlockedSites.Add(Letter.ToUpper());
    Save();
    UE_LOG(LogProgression, Log, TEXT("Unlocked site %s (balance %d)"), *Letter, GetBalance());
    OnChanged.Broadcast();
    return true;
}

int32 UProgressionSubsystem::GetBalance() const
{
    const UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this);
    const int32 Earned = J ? J->GetTotalScore() : 0;
    return FMath::Max(0, Earned - PointsSpent);
}

bool UProgressionSubsystem::CanBuy(EUpgrade Upgrade) const
{
    return !IsMaxed(Upgrade) && GetBalance() >= GetNextCost(Upgrade) && GetLockReason(Upgrade).IsEmpty();
}

bool UProgressionSubsystem::Buy(EUpgrade Upgrade)
{
    if (!CanBuy(Upgrade)) return false;
    PointsSpent += GetNextCost(Upgrade);
    // New fins or a new scooter go straight on
    if (Upgrade == EUpgrade::Fins) Unequipped.Remove(SupplyItems::Fins);
    if (Upgrade == EUpgrade::Scooter) Unequipped.Remove(SupplyItems::Scooter);
    if (Upgrade == EUpgrade::Tank) Unequipped.Remove(SupplyItems::AirTank);
    ++Levels[static_cast<int32>(Upgrade)];
    Save();
    UE_LOG(LogProgression, Log, TEXT("Bought %s level %d (balance %d)"), *GetUpgradeName(Upgrade).ToString(), GetLevel(Upgrade), GetBalance());
    OnChanged.Broadcast();
    return true;
}

FText UProgressionSubsystem::GetUpgradeName(EUpgrade Upgrade)
{
    return FText::FromString(FString(Def(Upgrade).Name));
}

FText UProgressionSubsystem::GetItemLabel(EUpgrade Upgrade) const
{
    const FNodeDef& D = Def(Upgrade);
    const int32 Next = FMath::Clamp(GetLevel(Upgrade), 0, GetMaxLevel(Upgrade) - 1);   // the item for the next buy, or the last one
    if (D.Item.IsValidIndex(Next)) return FText::FromString(D.Item[Next]);
    return GetUpgradeName(Upgrade);
}

FText UProgressionSubsystem::GetLevelLabel(EUpgrade Upgrade, int32 LevelIndex)
{
    const FNodeDef& D = Def(Upgrade);
    const int32 i = FMath::Clamp(LevelIndex, 0, GetMaxLevel(Upgrade) - 1);
    return D.Short.IsValidIndex(i) ? FText::FromString(D.Short[i]) : FText::FromString(FString::FromInt(i + 1));
}

int32 UProgressionSubsystem::GetLevelCost(EUpgrade Upgrade, int32 LevelIndex)
{
    return CostAt(Upgrade, LevelIndex);
}

FString UProgressionSubsystem::GetLockReason(EUpgrade Upgrade) const
{
    // Tree links between branches: the node you are about to buy needs another upgrade first
    const FNodeDef& D = Def(Upgrade);
    const int32 Next = GetLevel(Upgrade);          // index of the level being bought
    if (Next >= GetMaxLevel(Upgrade)) return FString();
    for (const FReq& R : { D.A, D.B })
    {
        if (R.Node == NoNode || Next < R.FromTier) continue;
        if (GetLevel(R.Node) < R.Tier)
            return FString::Printf(TEXT("needs %s %d"), Def(R.Node).Name, R.Tier);
    }
    return FString();
}

FText UProgressionSubsystem::GetNextEffectText(EUpgrade Upgrade) const
{
    const int32 L = GetLevel(Upgrade);
    switch (Upgrade)
    {
    case EUpgrade::SwimSpeed: return FText::FromString(FString::Printf(TEXT("+%.0f%% speed"), SpeedPerLevel * 100.f));
    case EUpgrade::Film:      return FText::FromString(FString::Printf(TEXT("+%d photos per dive"), FilmPerLevel));
    case EUpgrade::Breath:    return FText::FromString(FString::Printf(TEXT("+%.0f s of breath"), BreathPerLevel));
    default: break;
    }
    const FNodeDef& D = Def(Upgrade);
    return D.Effect.Num() > 0 ? FText::FromString(D.Effect[FMath::Clamp(L, 0, D.Effect.Num() - 1)]) : FText::GetEmpty();
}

float UProgressionSubsystem::GetCameraCooldownMultiplier() const
{
    return FMath::Max(0.06f, Pick(TEXT("cd"), GetLevel(EUpgrade::Camera), { 1.f, 0.6f, 0.35f, 0.22f, 0.15f, 0.1f })
        * Pick(TEXT("qs"), GetLevel(EUpgrade::QuickShutter), { 1.f, 0.85f, 0.7f, 0.55f }));
}
float UProgressionSubsystem::GetCameraRangeMultiplier() const
{
    return Pick(TEXT("rg"), GetLevel(EUpgrade::Camera), { 1.f, 1.3f, 1.6f, 2.1f, 2.8f, 3.6f })
        * Pick(TEXT("zl"), GetLevel(EUpgrade::ZoomLens), { 1.f, 1.2f, 1.4f, 1.6f });
}
float UProgressionSubsystem::GetCameraScoreMultiplier() const
{
    return Pick(TEXT("sc"), GetLevel(EUpgrade::Camera), { 1.f, 1.4f, 1.9f, 2.6f, 3.5f, 4.6f })
        * Pick(TEXT("ll"), GetLevel(EUpgrade::LuckyLens), { 1.f, 1.1f, 1.2f, 1.35f })
        * (1.f + GetCollectorScoreBonus());
}
float UProgressionSubsystem::GetFatigueGainMultiplier() const
{
    return Pick(TEXT("fg"), GetLevel(EUpgrade::Camera), { 1.f, 1.f, 1.f, 0.85f, 0.6f, 0.45f })
        * Pick(TEXT("fe"), GetLevel(EUpgrade::FreshEyes), { 1.f, 0.85f, 0.7f, 0.55f });
}
float UProgressionSubsystem::GetStrokeMultiplier() const         { return Pick(TEXT("st"), IsEquipped(SupplyItems::Fins) ? GetLevel(EUpgrade::Fins) : 0,   { 1.f, 1.3f, 1.6f, 2.0f }); }
float UProgressionSubsystem::GetDragMultiplier() const           { return Pick(TEXT("dr"), GetLevel(EUpgrade::Suit),   { 1.f, 0.8f, 0.65f, 0.5f }); }
float UProgressionSubsystem::GetBiteMultiplier() const           { return Pick(TEXT("bt"), GetLevel(EUpgrade::Suit),   { 1.f, 1.f, 0.85f, 0.5f }); }
float UProgressionSubsystem::GetScooterBatteryMultiplier() const  { return Pick(TEXT("sb"), GetLevel(EUpgrade::Scooter), { 1.f, 1.f, 1.6f, 2.5f }); }
float UProgressionSubsystem::GetScooterBoostMultiplier() const    { return Pick(TEXT("sv"), GetLevel(EUpgrade::Scooter), { 1.f, 1.f, 1.15f, 1.35f }); }
float UProgressionSubsystem::GetScooterRechargeMultiplier() const { return Pick(TEXT("sr"), GetLevel(EUpgrade::Scooter), { 1.f, 1.f, 1.5f, 2.2f }); }
float UProgressionSubsystem::GetFishWarinessMultiplier() const
{
    return FMath::Max(0.3f, Pick(TEXT("fw"), GetLevel(EUpgrade::Rebreather), { 1.f, 0.8f, 0.6f })
        * Pick(TEXT("gs"), GetLevel(EUpgrade::Sneaky), { 1.f, 0.85f, 0.7f, 0.55f }));
}
float UProgressionSubsystem::GetCompassRangeCm() const
{
    const int32 T = GetLevel(EUpgrade::Tracker);
    if (T >= 3) return -1.f;
    return T == 2 ? 25000.f : (T == 1 ? 10000.f : 5000.f);
}

float UProgressionSubsystem::GetMaxBreathSeconds() const
{
    // Cave totals: lungs +30 s per level (5 levels), rebreather {0,90,200} s, tank {0,150,400,700,1100} s
    return BaseBreathSeconds + BreathPerLevel * GetLevel(EUpgrade::Breath) + Pick(TEXT("rb"), GetLevel(EUpgrade::Rebreather), { 0.f, 90.f, 200.f })
        + Pick(TEXT("tk"), IsEquipped(SupplyItems::AirTank) ? GetLevel(EUpgrade::Tank) : 0, { 0.f, 150.f, 400.f, 700.f, 1100.f });
}

FString UProgressionSubsystem::GetLevelBar(EUpgrade Upgrade) const
{
    const int32 L = GetLevel(Upgrade);
    FString Out;
    const int32 Max = GetMaxLevel(Upgrade);
    for (int32 i = 0; i < Max; ++i) Out += (i < L) ? TEXT("#") : TEXT("-");
    return Out;
}

void UProgressionSubsystem::LogStatus() const
{
    FString Out = FString::Printf(TEXT("Progress: %d points to spend (%d spent). Rank %s (XP %d), %d/%d tiers, %d milestones, visit streak %d\n"),
        GetBalance(), PointsSpent, *GetRankTitle().ToString(), GetRankXP(), GetTotalTiersBought(), GetTotalTiers(), ClaimedMilestones.Num(), VisitStreak);
    for (int32 i = 0; i < static_cast<int32>(EUpgrade::Count); ++i)
    {
        const EUpgrade U = static_cast<EUpgrade>(i);
        Out += FString::Printf(TEXT("  %s [%s] next %d\n"), *GetUpgradeName(U).ToString(), *GetLevelBar(U), GetNextCost(U));
    }
    UE_LOG(LogProgression, Log, TEXT("%s"), *Out);
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Out);
}

void UProgressionSubsystem::DebugGive(int32 Points)
{
    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this)) J->AddBonus(Points, TEXT("Progress.Give"));
    OnChanged.Broadcast();
}

#if !UE_BUILD_SHIPPING
void UProgressionSubsystem::DebugMaxAll()
{
    for (int32 i = 0; i < Levels.Num(); ++i) Levels[i] = GetMaxLevel(static_cast<EUpgrade>(i));
    for (const TCHAR* Letter : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D") }) UnlockedSites.AddUnique(Letter);
    for (const FName Gear : { SupplyItems::TorchUpgrade, SupplyItems::Spotlight, SupplyItems::FlareUpgrade }) Wearables.AddUnique(Gear);
    for (const FMilestoneDef& M : Milestones()) ClaimedMilestones.AddUnique(FName(M.Id));   // no points paid: this is a test shortcut
    Save();
    OnChanged.Broadcast();
}
#endif

void UProgressionSubsystem::ResetAll()
{
    Levels.Init(0, static_cast<int32>(EUpgrade::Count));
    PointsSpent = 0;
    UnlockedSites.Reset();
    CarrySlots.Init(NAME_None, SupplyItems::NumCarrySlots);
    Wearables.Reset();
    Unequipped.Reset();
    ClaimedMilestones.Reset();
    LastVisitDay = 0;
    VisitStreak = 0;
    TotalVisits = 0;
    bVisitClaimedThisLaunch = false;
    Save();
    OnChanged.Broadcast();
}

// ---------------- skill tree queries (data driven) ----------------

FUpgradeBranchInfo UProgressionSubsystem::GetBranchInfo(EUpgradeBranch Branch) const
{
    FUpgradeBranchInfo Info;
    switch (Branch)
    {
    case EUpgradeBranch::Swim:
        Info.Id = FName(TEXT("swim"));      Info.Name = FText::FromString(TEXT("Swimming"));
        Info.Description = FText::FromString(TEXT("Swim faster and glide farther."));
        Info.Color = SwimGreen; break;
    case EUpgradeBranch::Breath:
        Info.Id = FName(TEXT("breath"));    Info.Name = FText::FromString(TEXT("Breathing"));
        Info.Description = FText::FromString(TEXT("Stay under the water for longer."));
        Info.Color = BreathCyan; break;
    case EUpgradeBranch::Camera:
        Info.Id = FName(TEXT("camera"));    Info.Name = FText::FromString(TEXT("Photography"));
        Info.Description = FText::FromString(TEXT("Take more, better photos."));
        Info.Color = CameraAmber; break;
    case EUpgradeBranch::Explorer:
        Info.Id = FName(TEXT("explorer"));  Info.Name = FText::FromString(TEXT("Exploration"));
        Info.Description = FText::FromString(TEXT("Find shy fish and learn their names."));
        Info.Color = ExplorerPurple; break;
    case EUpgradeBranch::Gear:
        Info.Id = FName(TEXT("gear"));      Info.Name = FText::FromString(TEXT("Gear and Lights"));  Info.ShortName = FText::FromString(TEXT("Gear"));
        Info.Description = FText::FromString(TEXT("Scooters, lights and dive tools."));
        Info.Color = GearOrange; break;
    default:
        Info.Id = FName(TEXT("collector")); Info.Name = FText::FromString(TEXT("Collector's Journal"));  Info.ShortName = FText::FromString(TEXT("Collection"));
        Info.Description = FText::FromString(TEXT("Find fish, take photos and finish missions to earn rewards."));
        Info.Color = CollectorPink; break;
    }
    if (Info.ShortName.IsEmpty()) Info.ShortName = Info.Name;
    if (Branch == EUpgradeBranch::Collector)
    {
        Info.NumUpgrades = 0;
        Info.TiersOwned = ClaimedMilestones.Num();
        Info.TiersTotal = Milestones().Num();
        return Info;
    }
    for (int32 i = 0; i < static_cast<int32>(EUpgrade::Count); ++i)
    {
        const EUpgrade U = static_cast<EUpgrade>(i);
        if (Def(U).Branch != Branch) continue;
        ++Info.NumUpgrades;
        Info.TiersOwned += GetLevel(U);
        Info.TiersTotal += GetMaxLevel(U);
    }
    return Info;
}

namespace
{
    // Display order of the upgrades inside each branch
    const TArray<EUpgrade>& DisplayOrder()
    {
        static const TArray<EUpgrade> Order = {
            EUpgrade::SwimSpeed, EUpgrade::Fins, EUpgrade::Suit,
            EUpgrade::Breath, EUpgrade::Tank, EUpgrade::Rebreather,
            EUpgrade::Camera, EUpgrade::Film, EUpgrade::QuickShutter, EUpgrade::ZoomLens, EUpgrade::FreshEyes, EUpgrade::LuckyLens,
            EUpgrade::Compass, EUpgrade::Tracker, EUpgrade::Sneaky,
            EUpgrade::Scooter,
        };
        return Order;
    }
}

int32 UProgressionSubsystem::GetBranchUpgradeCount(EUpgradeBranch Branch)
{
    int32 N = 0;
    for (const EUpgrade U : DisplayOrder()) N += (Def(U).Branch == Branch) ? 1 : 0;
    return N;
}

EUpgrade UProgressionSubsystem::GetBranchUpgrade(EUpgradeBranch Branch, int32 IndexInBranch)
{
    int32 N = 0;
    for (const EUpgrade U : DisplayOrder())
    {
        if (Def(U).Branch != Branch) continue;
        if (N == IndexInBranch) return U;
        ++N;
    }
    return EUpgrade::SwimSpeed;
}

bool UProgressionSubsystem::IsShopItemCaveOnly(FName Id)
{
    return Id == SupplyItems::FlareGun || Id == SupplyItems::FlareUpgrade || Id == SupplyItems::Spotlight
        || Id == SupplyItems::GlowStick || Id == SupplyItems::Harpoon || Id == SupplyItems::MedKit;
}

TArray<FName> UProgressionSubsystem::GetBranchShopItems(EUpgradeBranch Branch, bool bCaveApp) const
{
    TArray<FName> Out;
    if (Branch != EUpgradeBranch::Gear) return Out;
    for (const FName Id : { SupplyItems::TorchUpgrade, SupplyItems::Spotlight, SupplyItems::FlareGun, SupplyItems::FlareUpgrade,
                            SupplyItems::GlowStick, SupplyItems::Harpoon, SupplyItems::MedKit })
    {
        if (!bCaveApp && IsShopItemCaveOnly(Id)) continue;
        const FSupplyItem* Item = SupplyItems::Find(Id);
        if (Item && Item->bForSale) Out.Add(Id);
    }
    return Out;
}

FName UProgressionSubsystem::GetUpgradeId(EUpgrade Upgrade)
{
    return FName(Def(Upgrade).Id);
}

bool UProgressionSubsystem::FindUpgradeById(FName Id, EUpgrade& Out)
{
    for (int32 i = 0; i < static_cast<int32>(EUpgrade::Count); ++i)
    {
        if (FName(Def(static_cast<EUpgrade>(i)).Id) == Id) { Out = static_cast<EUpgrade>(i); return true; }
    }
    return false;
}

FText UProgressionSubsystem::GetUpgradeDescription(EUpgrade Upgrade)
{
    return FText::FromString(FString(Def(Upgrade).Kid));
}

EUpgradeBranch UProgressionSubsystem::GetUpgradeBranch(EUpgrade Upgrade)
{
    return Def(Upgrade).Branch;
}

FLinearColor UProgressionSubsystem::GetIconColor(EUpgrade Upgrade)
{
    return Def(Upgrade).Icon;
}

int32 UProgressionSubsystem::GetTierColorIndex(EUpgrade Upgrade, int32 Tier)
{
    if (Tier <= 0) return 0;
    const int32 Max = FMath::Max(1, GetMaxLevel(Upgrade));
    return FMath::Min(3, 1 + ((Tier - 1) * 3) / Max);
}

FLinearColor UProgressionSubsystem::GetTierColorByIndex(int32 ColorIndex)
{
    switch (ColorIndex)
    {
    case 1:  return FLinearColor(1.f, 0.85f, 0.1f);     // yellow
    case 2:  return FLinearColor(0.2f, 0.5f, 1.f);      // blue
    case 3:  return FLinearColor(0.65f, 0.3f, 0.95f);   // purple
    default: return FLinearColor(0.5f, 0.52f, 0.55f);   // not owned: grey
    }
}

FUpgradeInfo UProgressionSubsystem::GetUpgradeInfo(EUpgrade Upgrade) const
{
    const FNodeDef& D = Def(Upgrade);
    FUpgradeInfo Info;
    Info.Upgrade = Upgrade;
    Info.Id = FName(D.Id);
    Info.Branch = D.Branch;
    Info.Name = GetUpgradeName(Upgrade);
    Info.Description = FText::FromString(FString(D.Kid));
    Info.Tier = GetLevel(Upgrade);
    Info.MaxTier = GetMaxLevel(Upgrade);
    Info.bMaxed = Info.Tier >= Info.MaxTier;
    Info.NextCost = Info.bMaxed ? 0 : GetNextCost(Upgrade);
    Info.NextItemName = GetItemLabel(Upgrade);
    Info.NextTierLabel = GetLevelLabel(Upgrade, FMath::Min(Info.Tier, Info.MaxTier - 1));
    Info.NextEffect = GetNextEffectText(Upgrade);
    Info.IconColor = D.Icon;
    Info.TierColor = GetTierColor(Upgrade, Info.Tier);
    Info.NextTierColor = GetTierColor(Upgrade, Info.bMaxed ? Info.Tier : Info.Tier + 1);
    Info.LockReason = GetLockReason(Upgrade);
    Info.bLocked = !Info.LockReason.IsEmpty();
    Info.bAffordable = !Info.bMaxed && GetBalance() >= Info.NextCost;
    Info.bCanBuy = CanBuy(Upgrade);
    return Info;
}

FUpgradeInfo UProgressionSubsystem::GetUpgradeInfoAt(int32 Index) const
{
    return GetUpgradeInfo(static_cast<EUpgrade>(FMath::Clamp(Index, 0, static_cast<int32>(EUpgrade::Count) - 1)));
}

int32 UProgressionSubsystem::GetTotalTiersBought() const
{
    int32 N = 0;
    for (int32 i = 0; i < static_cast<int32>(EUpgrade::Count); ++i) N += GetLevel(static_cast<EUpgrade>(i));
    return N;
}

int32 UProgressionSubsystem::GetTotalTiers()
{
    int32 N = 0;
    for (int32 i = 0; i < static_cast<int32>(EUpgrade::Count); ++i) N += GetMaxLevel(static_cast<EUpgrade>(i));
    return N;
}

float UProgressionSubsystem::GetTreeCompletion() const
{
    const int32 Total = GetTotalTiers() + Milestones().Num();
    return Total > 0 ? FMath::Clamp(static_cast<float>(GetTotalTiersBought() + ClaimedMilestones.Num()) / Total, 0.f, 1.f) : 0.f;
}

// ---------------- collector milestones ----------------

int32 UProgressionSubsystem::GetMilestoneCount()
{
    return Milestones().Num();
}

int32 UProgressionSubsystem::MilestoneValue(int32 Metric) const
{
    UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this);
    if (!J) return 0;
    switch (Metric)
    {
    case 0:  return J->GetDiscoveredCount();
    case 1:  return J->GetPhotosTaken();
    default: return J->GetGoalsCompleted();
    }
}

int32 UProgressionSubsystem::MilestoneTarget(int32 Metric, int32 BaseTarget) const
{
    // Fish goals assume a 25-species reef (2/5/10/15/25). With fewer species they scale down (9 species: 1/2/4/6/9), so the
    // last one is always "find every fish" and none is out of reach.
    constexpr int32 DesignSpecies = 25;
    if (Metric != 0) return BaseTarget;
    UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this);
    const int32 Species = J ? J->GetSpeciesTotal() : 0;
    if (Species <= 0 || Species >= DesignSpecies) return BaseTarget;
    return FMath::Clamp(FMath::DivideAndRoundUp(BaseTarget * Species, DesignSpecies), 1, Species);
}

FCollectorMilestoneInfo UProgressionSubsystem::GetMilestoneInfo(int32 Index) const
{
    FCollectorMilestoneInfo Info;
    const TArray<FMilestoneDef>& Table = Milestones();
    if (!Table.IsValidIndex(Index)) return Info;
    const FMilestoneDef& M = Table[Index];
    Info.Id = FName(M.Id);
    Info.Name = FText::FromString(FString(M.Name));
    Info.Metric = M.Metric;
    Info.Target = MilestoneTarget(M.Metric, M.Target);
    Info.RewardPoints = M.Reward;
    Info.bClaimed = ClaimedMilestones.Contains(Info.Id);
    Info.Current = FMath::Min(MilestoneValue(M.Metric), Info.Target);
    if (M.Metric == 0)      Info.Description = FText::FromString(FString::Printf(TEXT("Find %d different fish"), Info.Target));
    else if (M.Metric == 1) Info.Description = FText::FromString(FString::Printf(TEXT("Take %d photos"), Info.Target));
    else                    Info.Description = FText::FromString(FString::Printf(TEXT("Finish %d Photo Safari missions"), Info.Target));
    return Info;
}

int32 UProgressionSubsystem::ClaimReadyMilestones(TArray<FString>* OutNames)
{
    UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this);
    if (!J) return 0;
    int32 Paid = 0;
    bool bAny = false;
    for (const FMilestoneDef& M : Milestones())
    {
        const FName Id(M.Id);
        if (ClaimedMilestones.Contains(Id) || MilestoneValue(M.Metric) < MilestoneTarget(M.Metric, M.Target)) continue;
        ClaimedMilestones.Add(Id);
        J->AddBonus(M.Reward, FString::Printf(TEXT("Milestone: %s"), M.Name));
        Paid += M.Reward;
        bAny = true;
        if (OutNames) OutNames->Add(FString(M.Name));
    }
    if (bAny)
    {
        Save();
        OnChanged.Broadcast();
    }
    return Paid;
}

float UProgressionSubsystem::GetCollectorScoreBonus() const
{
    return MilestoneScoreBonus * ClaimedMilestones.Num();
}

// ---------------- dive rank ----------------

int32 UProgressionSubsystem::GetRankXP() const
{
    int32 XP = GetLifetimePoints() / 50 + GetTotalTiersBought() * 5 + ClaimedMilestones.Num() * 10;
    if (const UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this))
    {
        XP += J->GetDiscoveredCount() * 4 + J->GetGoalsCompleted() * 3;
    }
    return XP;
}

int32 UProgressionSubsystem::GetRankCount()
{
    return Ranks().Num();
}

int32 UProgressionSubsystem::GetRankIndex() const
{
    const int32 XP = GetRankXP();
    const TArray<FRankDef>& Table = Ranks();
    int32 Best = 0;
    for (int32 i = 0; i < Table.Num(); ++i) if (XP >= Table[i].XP) Best = i;
    return Best;
}

FText UProgressionSubsystem::GetRankTitleAt(int32 RankIndex)
{
    const TArray<FRankDef>& Table = Ranks();
    return FText::FromString(FString(Table[FMath::Clamp(RankIndex, 0, Table.Num() - 1)].Title));
}

FText UProgressionSubsystem::GetNextRankTitle() const
{
    const int32 R = GetRankIndex();
    return R + 1 < GetRankCount() ? GetRankTitleAt(R + 1) : FText::GetEmpty();
}

float UProgressionSubsystem::GetRankProgress() const
{
    const int32 R = GetRankIndex();
    if (R + 1 >= GetRankCount()) return 1.f;
    const TArray<FRankDef>& Table = Ranks();
    const float Span = static_cast<float>(FMath::Max(1, Table[R + 1].XP - Table[R].XP));
    return FMath::Clamp((GetRankXP() - Table[R].XP) / Span, 0.f, 1.f);
}

int32 UProgressionSubsystem::GetRankXPToNext() const
{
    const int32 R = GetRankIndex();
    return R + 1 >= GetRankCount() ? 0 : FMath::Max(0, Ranks()[R + 1].XP - GetRankXP());
}

FLinearColor UProgressionSubsystem::GetRankColor(int32 RankIndex)
{
    const TArray<FRankDef>& Table = Ranks();
    return Table[FMath::Clamp(RankIndex, 0, Table.Num() - 1)].Color;
}

// ---------------- visit bonus ----------------

int32 UProgressionSubsystem::GetDaySeed()
{
    const int32 Days = (FDateTime::Now().GetDate() - FDateTime(2024, 1, 1)).GetDays();
    return FMath::Max(1, Days);
}

int32 UProgressionSubsystem::ComputeVisitBonus(int32 Today, int32& OutStreak) const
{
    if (LastVisitDay <= 0)
    {
        OutStreak = 1;
        return 60;                                  // very first visit: a small head start
    }
    if (LastVisitDay == Today)
    {
        OutStreak = FMath::Max(1, VisitStreak);
        return 50;                                  // back again the same day
    }
    OutStreak = (LastVisitDay == Today - 1) ? VisitStreak + 1 : 1;
    return 100 + 25 * FMath::Clamp(OutStreak - 1, 0, 6);   // a new day: 100, growing to 250 over a week of daily visits
}

int32 UProgressionSubsystem::PreviewVisitBonus() const
{
    int32 Streak = 0;
    return bVisitClaimedThisLaunch ? 0 : ComputeVisitBonus(GetDaySeed(), Streak);
}

int32 UProgressionSubsystem::ClaimVisitBonus()
{
    if (bVisitClaimedThisLaunch) return 0;
    const int32 Today = GetDaySeed();
    int32 Streak = 0;
    const int32 Bonus = ComputeVisitBonus(Today, Streak);
    bVisitClaimedThisLaunch = true;
    LastVisitDay = Today;
    VisitStreak = Streak;
    ++TotalVisits;
    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this)) J->AddBonus(Bonus, TEXT("Welcome dive bonus"));
    Save();
    OnChanged.Broadcast();
    return Bonus;
}

// ---------------- equipment, carry slots and the supply shop ----------------
namespace
{
    bool UpgradeFor(FName Id, EUpgrade& Out)
    {
        if (Id == SupplyItems::Fins) { Out = EUpgrade::Fins; return true; }
        if (Id == SupplyItems::Scooter) { Out = EUpgrade::Scooter; return true; }
        if (Id == SupplyItems::AirTank) { Out = EUpgrade::Tank; return true; }
        return false;
    }
}

bool UProgressionSubsystem::Owns(FName Id) const
{
    EUpgrade U;
    return UpgradeFor(Id, U) ? GetLevel(U) >= 1 : Wearables.Contains(Id);
}

bool UProgressionSubsystem::SetEquipped(FName Id, bool bOn)
{
    if (!Owns(Id)) return false;
    if (bOn) Unequipped.Remove(Id);
    else
    {
        Unequipped.AddUnique(Id);
    }
    Save();
    OnChanged.Broadcast();
    return true;
}

bool UProgressionSubsystem::IsSlotOpen(int32 Slot) const
{
    return Slot >= 0 && Slot < SupplyItems::NumCarrySlots;
}

int32 UProgressionSubsystem::GetOpenSlotCount() const
{
    int32 N = 0;
    for (int32 i = 0; i < SupplyItems::NumCarrySlots; ++i) N += IsSlotOpen(i) ? 1 : 0;
    return N;
}

int32 UProgressionSubsystem::GetUsedSlots() const
{
    int32 N = 0;
    for (int32 i = 0; i < CarrySlots.Num(); ++i) N += (IsSlotOpen(i) && !CarrySlots[i].IsNone()) ? 1 : 0;
    return N;
}

void UProgressionSubsystem::SetSlotItem(int32 Slot, FName Id)
{
    if (!CarrySlots.IsValidIndex(Slot) || CarrySlots[Slot] == Id) return;
    CarrySlots[Slot] = Id;
    Save();
    OnChanged.Broadcast();
}

FString UProgressionSubsystem::GetShopName(FName Id) const
{
    EUpgrade U;
    if (UpgradeFor(Id, U)) return GetItemLabel(U).ToString();
    const FSupplyItem* Info = SupplyItems::Find(Id);
    return Info ? FString(Info->Name) : Id.ToString();
}

int32 UProgressionSubsystem::GetShopCost(FName Id) const
{
    EUpgrade U;
    if (UpgradeFor(Id, U)) return GetNextCost(U);
    const FSupplyItem* Info = SupplyItems::Find(Id);
    return Info ? Info->Cost : 0;
}

FString UProgressionSubsystem::GetShopBlock(FName Id) const
{
    EUpgrade U;
    if (UpgradeFor(Id, U)) return IsMaxed(U) ? FString(TEXT("owned")) : GetLockReason(U);
    const FSupplyItem* Info = SupplyItems::Find(Id);
    if (!Info || !Info->bForSale) return TEXT("coming soon");
    // The spotlight replaces the dive light, so the light has to be maxed out first
    if (Id == SupplyItems::Spotlight && !Wearables.Contains(SupplyItems::TorchUpgrade) && !Wearables.Contains(SupplyItems::Spotlight)) return TEXT("needs dive light upgrade");
    return (Info->Slot != EGearSlot::None && Wearables.Contains(Id)) ? FString(TEXT("owned")) : FString();
}

bool UProgressionSubsystem::BuyItem(FName Id)
{
    if (!GetShopBlock(Id).IsEmpty() || GetBalance() < GetShopCost(Id)) return false;
    EUpgrade U;
    if (UpgradeFor(Id, U)) return Buy(U);
    PointsSpent += GetShopCost(Id);
    Save();
    OnChanged.Broadcast();
    return true;
}

void UProgressionSubsystem::ReturnItem(FName Id)
{
    EUpgrade U;
    if (UpgradeFor(Id, U))
    {
        if (GetLevel(U) <= 0) return;
        --Levels[static_cast<int32>(U)];
        PointsSpent = FMath::Max(0, PointsSpent - GetNextCost(U));
    }
    else
    {
        PointsSpent = FMath::Max(0, PointsSpent - GetShopCost(Id));
    }
    Save();
    OnChanged.Broadcast();
}

void UProgressionSubsystem::EquipPurchase(FName Id)
{
    EUpgrade U;
    if (!UpgradeFor(Id, U)) Wearables.AddUnique(Id);
    Unequipped.Remove(Id);
    Save();
    OnChanged.Broadcast();
}

void UProgressionSubsystem::DebugGiveEquipment(FName Id)
{
    EUpgrade U;
    if (UpgradeFor(Id, U)) Levels[static_cast<int32>(U)] = FMath::Max(1, GetLevel(U));
    EquipPurchase(Id);
}

namespace
{
    UProgressionSubsystem* FindProgress(UWorld* Given)
    {
        if (UProgressionSubsystem* P = UProgressionSubsystem::Get(Given)) return P;
        if (GEngine)
        {
            for (const FWorldContext& C : GEngine->GetWorldContexts())
            {
                if (C.WorldType == EWorldType::PIE || C.WorldType == EWorldType::Game)
                    if (UProgressionSubsystem* P = UProgressionSubsystem::Get(C.World())) return P;
            }
        }
        return nullptr;
    }
}

static FAutoConsoleCommandWithWorld GProgressStatus(TEXT("Progress.Status"), TEXT("Points to spend and upgrade levels"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (const UProgressionSubsystem* P = FindProgress(W)) P->LogStatus(); }));

static FAutoConsoleCommandWithWorldAndArgs GProgressGive(TEXT("Progress.Give"), TEXT("Progress.Give <points>: adds points (testing)"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
    { if (UProgressionSubsystem* P = FindProgress(W)) P->DebugGive(A.Num() ? FCString::Atoi(*A[0]) : 500); }));

static FAutoConsoleCommandWithWorld GProgressReset(TEXT("Progress.Reset"), TEXT("Resets upgrades and points spent"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (UProgressionSubsystem* P = FindProgress(W)) P->ResetAll(); }));

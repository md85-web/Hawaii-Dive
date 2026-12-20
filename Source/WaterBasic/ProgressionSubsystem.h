#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameFramework/SaveGame.h"
#include "ProgressionSubsystem.generated.h"

UENUM(BlueprintType)
enum class EUpgrade : uint8
{
    SwimSpeed,
    Film,
    Breath,
    // Gear: one-time purchases in tiers
    Camera,      // Mk II, Mk III: shorter shutter delay, longer range, higher photo score
    Fins,        // II, Pro: stronger strokes
    Suit,        // II, Pro: less drag
    Scooter,     // hold A (or Shift) to boost, limited battery. Tier II and Turbo: bigger battery, faster, quicker recharge
    Rebreather,  // late game: extra breath and quieter bubbles, so fish stay calmer
    Compass,     // one-time: wrist compass that points at the nearest fish you have not photographed yet
    Tracker,     // tiers: compass range 100 m / 250 m / whole reef, then shows the species name
    Tank,        // air tank, then bigger bottles
    // Added with the 2026 skill-tree redesign (appended, so old saves keep their levels)
    QuickShutter, // Camera branch: shorter wait between photos
    ZoomLens,     // Camera branch: longer photo range
    FreshEyes,    // Camera branch: repeat photos of the same fish fade more slowly
    LuckyLens,    // Camera branch: every photo scores more
    Sneaky,       // Explorer branch: fish are less scared of the diver
    Count UMETA(Hidden)
};

// The branches of the skill tree, in display order. Collector has no bought upgrades: its rewards are milestones (see GetMilestoneInfo).
// Gear holds the scooter plus the supply shop items (dive light, flares...): see GetBranchShopItems.
UENUM(BlueprintType)
enum class EUpgradeBranch : uint8
{
    Swim,
    Breath,
    Camera,
    Explorer,
    Gear,
    Collector,
    Count UMETA(Hidden)
};

USTRUCT(BlueprintType)
struct FUpgradeBranchInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Progression") FName Id;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText Name;
    // A shorter name that fits a menu tab (same as Name when Name is already short)
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText ShortName;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText Description;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FLinearColor Color = FLinearColor::White;
    // Bought upgrades in this branch (0 for Collector)
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 NumUpgrades = 0;
    // Tiers bought / available in the branch (Collector: milestones claimed / total)
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 TiersOwned = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 TiersTotal = 0;
};

USTRUCT(BlueprintType)
struct FUpgradeInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Progression") EUpgrade Upgrade = EUpgrade::SwimSpeed;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FName Id;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") EUpgradeBranch Branch = EUpgradeBranch::Swim;
    // Player-facing name (e.g. "Strong Kicks") and one-line description
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText Name;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText Description;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 Tier = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 MaxTier = 0;
    // Cost of the next tier (0 when maxed)
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 NextCost = 0;
    // Name of the item the next tier gives ("Camera Mk II"), short tier label ("Mk II"), and what it does
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText NextItemName;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText NextTierLabel;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText NextEffect;
    // Branch-themed icon colour (always the same for this upgrade)
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FLinearColor IconColor = FLinearColor::White;
    // Colour of the owned tier: grey (none), yellow, blue, purple
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FLinearColor TierColor = FLinearColor::Gray;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FLinearColor NextTierColor = FLinearColor::Gray;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") bool bMaxed = false;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") bool bCanBuy = false;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") bool bAffordable = false;
    // True when a prerequisite is missing; LockReason says which ("needs Film Roll 2")
    UPROPERTY(BlueprintReadOnly, Category = "Progression") bool bLocked = false;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FString LockReason;
};

USTRUCT(BlueprintType)
struct FCollectorMilestoneInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Progression") FName Id;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText Name;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") FText Description;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 Current = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 Target = 1;
    // Points handed out the moment the milestone is claimed
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 RewardPoints = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Progression") bool bClaimed = false;
    // 0 = fish found, 1 = photos taken, 2 = Photo Safari goals finished
    UPROPERTY(BlueprintReadOnly, Category = "Progression") int32 Metric = 0;
};

// Saved separately from the photo journal (slot "Progression")
UCLASS()
class WATERBASIC_API UProgressionSaveGame : public USaveGame
{
    GENERATED_BODY()

public:
    // 1 = original tree; 2 = redesign (more upgrades, collector milestones, visit bonus). Version 1 saves load unchanged.
    UPROPERTY(SaveGame)
    int32 Version = 2;

    // Points spent in the shop, ever. Balance = journal lifetime score - this.
    UPROPERTY(SaveGame)
    int32 PointsSpent = 0;

    // Level per upgrade, indexed by EUpgrade
    UPROPERTY(SaveGame)
    TArray<int32> Levels;

    // Letters of the dive sites bought with points (B is always open)
    UPROPERTY(SaveGame)
    TArray<FString> UnlockedSites;

    // What is in each carry slot (see SupplyItems.h)
    UPROPERTY(SaveGame)
    TArray<FName> CarrySlots;

    // One-off purchases that are worn (none sold at the moment)
    UPROPERTY(SaveGame)
    TArray<FName> Wearables;

    // Owned equipment the diver has taken off (so older saves keep their fins and scooter on)
    UPROPERTY(SaveGame)
    TArray<FName> Unequipped;

    // Collector milestones already claimed (ids)
    UPROPERTY(SaveGame)
    TArray<FName> ClaimedMilestones;

    // Visit bonus bookkeeping (no accounts: only local dates)
    UPROPERTY(SaveGame)
    int32 LastVisitDay = 0;

    UPROPERTY(SaveGame)
    int32 VisitStreak = 0;

    UPROPERTY(SaveGame)
    int32 TotalVisits = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnProgressionChanged);

// Spend photo points on upgrades: faster swimming, more film, longer breath.
//
// Points are the journal's lifetime score (photos plus Photo Safari bonuses); spending never lowers the
// journal's score, it is tracked here as PointsSpent, so lifetime stats stay honest.
// A GAME INSTANCE subsystem, so upgrades survive level changes.
// Effects: speed multiplier on the swim component, extra film per roll, max breath seconds.
// Console: Progress.Status, Progress.Give <points> (testing), Progress.Reset.
UCLASS()
class WATERBASIC_API UProgressionSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    static UProgressionSubsystem* Get(const UObject* WorldContext);

    // Skills (speed, film, breath) go to level 5; gear has its own tier count. See GetMaxLevel.
    static constexpr int32 MaxLevel = 5;

    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetMaxLevel(EUpgrade Upgrade);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static bool IsGear(EUpgrade Upgrade) { return Upgrade >= EUpgrade::Camera && Upgrade < EUpgrade::Count; }

    // ---- Shop ----
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetLevel(EUpgrade Upgrade) const;

    UFUNCTION(BlueprintPure, Category = "Progression")
    bool IsMaxed(EUpgrade Upgrade) const { return GetLevel(Upgrade) >= GetMaxLevel(Upgrade); }

    // Points to buy the NEXT level (0 when maxed)
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetNextCost(EUpgrade Upgrade) const;

    // Lifetime points earned minus points spent (never negative)
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetBalance() const;

    // ---- Dive site unlocks: by lifetime points earned (spending in the shops does not lock a site again) ----

    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetLifetimePoints() const;

    // Points a site costs to unlock (by its board letter). B (beginner) is open from the start.
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetSiteUnlockPoints(const FString& Letter);

    UFUNCTION(BlueprintPure, Category = "Progression")
    bool IsSiteUnlocked(const FString& Letter) const;

    UFUNCTION(BlueprintPure, Category = "Progression")
    bool CanBuySite(const FString& Letter) const;

    // Spends GetSiteUnlockPoints and opens the site for good
    UFUNCTION(BlueprintCallable, Category = "Progression")
    bool BuySite(const FString& Letter);

    UFUNCTION(BlueprintPure, Category = "Progression")
    bool CanBuy(EUpgrade Upgrade) const;

    // Spends the points and raises the level. False if maxed or too few points.
    UFUNCTION(BlueprintCallable, Category = "Progression")
    bool Buy(EUpgrade Upgrade);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static FText GetUpgradeName(EUpgrade Upgrade);

    // Name of the item the next purchase gives (gear: "Camera Mk II"); the current item when maxed
    UFUNCTION(BlueprintPure, Category = "Progression")
    FText GetItemLabel(EUpgrade Upgrade) const;

    // What the next level does, e.g. "+8% swim speed"
    UFUNCTION(BlueprintPure, Category = "Progression")
    FText GetNextEffectText(EUpgrade Upgrade) const;

    // Short name of the item at a given level index (0 = the first purchase), e.g. "Mk II", "Pro", "III"
    UFUNCTION(BlueprintPure, Category = "Progression")
    static FText GetLevelLabel(EUpgrade Upgrade, int32 LevelIndex);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetLevelCost(EUpgrade Upgrade, int32 LevelIndex);

    // Empty when the next level of this upgrade can be bought; otherwise why not ("needs Film 2"): the tree's links between branches
    UFUNCTION(BlueprintPure, Category = "Progression")
    FString GetLockReason(EUpgrade Upgrade) const;

    // Level pips, e.g. "###--" (plain characters so every font draws them)
    UFUNCTION(BlueprintPure, Category = "Progression")
    FString GetLevelBar(EUpgrade Upgrade) const;

    // ================= Skill tree (data driven) =================
    // Every upgrade is a row in a table (id, branch, display name, tiers, cost per tier, prerequisites). The index of a row is its
    // EUpgrade value. Render branches with GetBranchCount/GetBranchInfo/GetBranchUpgrade, each row with GetUpgradeInfo, buy with Buy.

    static int32 GetUpgradeCount() { return static_cast<int32>(EUpgrade::Count); }

    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetBranchCount() { return static_cast<int32>(EUpgradeBranch::Count); }

    UFUNCTION(BlueprintPure, Category = "Progression")
    FUpgradeBranchInfo GetBranchInfo(EUpgradeBranch Branch) const;

    // Upgrades in a branch, in display order (Collector has none)
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetBranchUpgradeCount(EUpgradeBranch Branch);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static EUpgrade GetBranchUpgrade(EUpgradeBranch Branch, int32 IndexInBranch);

    // Supply shop items shown in a branch (Gear: dive light, spotlight, flares, glow sticks, harpoon, med kit). Price them with
    // GetShopName/GetShopCost/GetShopBlock and buy with BuyItem. bCaveApp false hides the cave-only items (harpoon, med kit, flares...).
    TArray<FName> GetBranchShopItems(EUpgradeBranch Branch, bool bCaveApp) const;
    static bool IsShopItemCaveOnly(FName Id);

    UFUNCTION(BlueprintPure, Category = "Progression")
    FUpgradeInfo GetUpgradeInfo(EUpgrade Upgrade) const;

    // Same, by table index (0 .. GetUpgradeCount()-1)
    UFUNCTION(BlueprintPure, Category = "Progression")
    FUpgradeInfo GetUpgradeInfoAt(int32 Index) const;

    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetTier(EUpgrade Upgrade) const { return GetLevel(Upgrade); }

    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetMaxTier(EUpgrade Upgrade) { return GetMaxLevel(Upgrade); }

    UFUNCTION(BlueprintPure, Category = "Progression")
    static FName GetUpgradeId(EUpgrade Upgrade);

    static bool FindUpgradeById(FName Id, EUpgrade& Out);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static FText GetUpgradeDescription(EUpgrade Upgrade);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static EUpgradeBranch GetUpgradeBranch(EUpgrade Upgrade);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static FLinearColor GetIconColor(EUpgrade Upgrade);

    // Tier colour convention: 0 none (grey), 1 yellow, 2 blue, 3 purple. Spread across the upgrade's tiers (a 5-tier upgrade: 1-2 yellow, 3-4 blue, 5 purple).
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetTierColorIndex(EUpgrade Upgrade, int32 Tier);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static FLinearColor GetTierColorByIndex(int32 ColorIndex);

    UFUNCTION(BlueprintPure, Category = "Progression")
    static FLinearColor GetTierColor(EUpgrade Upgrade, int32 Tier) { return GetTierColorByIndex(GetTierColorIndex(Upgrade, Tier)); }

    // Colour of the tier the diver owns now (for tinting fins, camera, scooter)
    UFUNCTION(BlueprintPure, Category = "Progression")
    FLinearColor GetOwnedTierColor(EUpgrade Upgrade) const { return GetTierColor(Upgrade, GetLevel(Upgrade)); }

    // Tiers bought across the whole tree, and the most there could be
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetTotalTiersBought() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetTotalTiers();
    // 0..1: bought tiers plus claimed milestones, over everything
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetTreeCompletion() const;

    // ---- Collector / Journal milestones: earned by playing, not bought. Each one pays points once and adds a little score bonus. ----
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetMilestoneCount();

    UFUNCTION(BlueprintPure, Category = "Progression")
    FCollectorMilestoneInfo GetMilestoneInfo(int32 Index) const;

    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetMilestonesClaimed() const { return ClaimedMilestones.Num(); }

    // Claims every milestone that has been reached: pays the points and returns the total. Names of the new ones go into OutNames.
    // Call when a menu opens and when a dive ends, then show "Milestone: <name> +<points>".
    int32 ClaimReadyMilestones(TArray<FString>* OutNames = nullptr);

    // Extra photo score from claimed milestones, as a fraction (0.04 = +4%)
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetCollectorScoreBonus() const;

    // ---- Dive rank (Surface Swimmer ... Master Diver): from total progress (points earned, tiers bought, fish found, goals, milestones) ----
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetRankXP() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetRankCount();
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetRankIndex() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    static FText GetRankTitleAt(int32 RankIndex);
    UFUNCTION(BlueprintPure, Category = "Progression")
    FText GetRankTitle() const { return GetRankTitleAt(GetRankIndex()); }
    // Next rank's title; empty at the top rank
    UFUNCTION(BlueprintPure, Category = "Progression")
    FText GetNextRankTitle() const;
    // 0..1 progress from this rank to the next (1 at the top rank)
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetRankProgress() const;
    // XP still needed for the next rank (0 at the top)
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetRankXPToNext() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    static FLinearColor GetRankColor(int32 RankIndex);

    // ---- Visit bonus (no accounts: remembers only the local date). Once per app launch, on the first dive. ----
    UFUNCTION(BlueprintPure, Category = "Progression")
    bool IsVisitBonusAvailable() const { return !bVisitClaimedThisLaunch; }
    // What ClaimVisitBonus would pay right now
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 PreviewVisitBonus() const;
    // Pays the bonus (as journal bonus points) and returns it; 0 when already claimed this launch
    UFUNCTION(BlueprintCallable, Category = "Progression")
    int32 ClaimVisitBonus();
    // Days in a row the diver has come back (including today once claimed)
    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetVisitStreak() const { return VisitStreak; }
    // A number that changes once per calendar day: use it to pick the "Fish of the Day" or the day's featured goal
    UFUNCTION(BlueprintPure, Category = "Progression")
    static int32 GetDaySeed();

    // ---- Effects ----
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetSpeedMultiplier() const { return 1.f + SpeedPerLevel * GetLevel(EUpgrade::SwimSpeed); }

    UFUNCTION(BlueprintPure, Category = "Progression")
    int32 GetExtraFilm() const { return FilmPerLevel * GetLevel(EUpgrade::Film); }

    // Full lungs, in seconds under water
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetMaxBreathSeconds() const;

    // Camera
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetCameraCooldownMultiplier() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetCameraRangeMultiplier() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetCameraScoreMultiplier() const;

    // Fins: scales hand-stroke impulses
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetStrokeMultiplier() const;

    // Suit: scales water drag (lower = glide further)
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetDragMultiplier() const;

    // Owned AND in the equipment slot
    UFUNCTION(BlueprintPure, Category = "Progression")
    bool HasScooter() const { return IsEquipped(FName(TEXT("Scooter"))); }

    // Wrist compass (left wrist). Range in cm: 5000 with the compass alone, then by tracker tier; <0 = unlimited.
    UFUNCTION(BlueprintPure, Category = "Progression")
    bool HasCompass() const { return GetLevel(EUpgrade::Compass) >= 1; }
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetCompassRangeCm() const;
    // Tracker II and up: the compass names the species it points at
    UFUNCTION(BlueprintPure, Category = "Progression")
    bool CompassShowsName() const { return GetLevel(EUpgrade::Tracker) >= 2; }

    // Scooter tiers scale the component's base values (battery, boost, recharge)
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetScooterBatteryMultiplier() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetScooterBoostMultiplier() const;
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetScooterRechargeMultiplier() const;

    // Armoured suit (top tier): hostile bites drain less air
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetBiteMultiplier() const;

    // Rebreather: fish notice and flee from the diver at a shorter distance (1 = normal)
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetFishWarinessMultiplier() const;

    // Master camera tiers: repeat-photo fatigue builds more slowly (1 = normal)
    UFUNCTION(BlueprintPure, Category = "Progression")
    float GetFatigueGainMultiplier() const;

    // ---- Equipment slots (fins, scooter, belt, vest, backpack) ----
    bool Owns(FName Id) const;
    bool IsEquipped(FName Id) const { return Owns(Id) && !Unequipped.Contains(Id); }
    // False if not owned, or if it is a belt/vest/backpack that still has something in it
    bool SetEquipped(FName Id, bool bOn);

    // ---- Carry slots ----
    FName GetSlotItem(int32 Slot) const { return CarrySlots.IsValidIndex(Slot) ? CarrySlots[Slot] : FName(); }
    void SetSlotItem(int32 Slot, FName Id);
    bool IsSlotOpen(int32 Slot) const;
    int32 GetOpenSlotCount() const;
    int32 GetUsedSlots() const;

    // ---- Supply shop ----
    FString GetShopName(FName Id) const;
    int32 GetShopCost(FName Id) const;
    FString GetShopBlock(FName Id) const;      // empty = for sale
    bool BuyItem(FName Id);                    // picked up off the counter
    void ReturnItem(FName Id);                 // put back: full refund
    void EquipPurchase(FName Id);              // kept equipment goes into its slot
    void DebugGiveEquipment(FName Id);

    // ---- Tuning ----
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression")
    float SpeedPerLevel = 0.08f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression")
    int32 FilmPerLevel = 6;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression", meta = (Units = "s"))
    float BaseBreathSeconds = 60.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Progression", meta = (Units = "s"))
    float BreathPerLevel = 30.f;

    UPROPERTY(BlueprintAssignable, Category = "Progression")
    FOnProgressionChanged OnChanged;

    void LogStatus() const;
    void DebugGive(int32 Points);
    void ResetAll();
#if !UE_BUILD_SHIPPING
    // Dev tools (testing builds only): every upgrade to its top tier and every dive site open
    void DebugMaxAll();
#endif

private:
    void Load();
    void Save();

    TArray<int32> Levels;
    TArray<FString> UnlockedSites;
    TArray<FName> CarrySlots;
    TArray<FName> Wearables;
    TArray<FName> Unequipped;
    TArray<FName> ClaimedMilestones;
    int32 PointsSpent = 0;
    int32 LastVisitDay = 0;
    int32 VisitStreak = 0;
    int32 TotalVisits = 0;
    bool bVisitClaimedThisLaunch = false;

    int32 ComputeVisitBonus(int32 Today, int32& OutStreak) const;
    int32 MilestoneValue(int32 Metric) const;
    // A milestone's goal. Fish goals are written for a 25-species reef and shrink to fit a smaller field guide, so every one can be earned.
    int32 MilestoneTarget(int32 Metric, int32 BaseTarget) const;

    static const FString SlotName;
};

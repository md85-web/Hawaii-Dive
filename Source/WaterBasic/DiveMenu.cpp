#include "DiveMenu.h"
#include "DiveTravel.h"
#include "DiveUIBuild.h"
#include "HandTouchPad.h"
#include "ProgressionSubsystem.h"
#include "SupplyItems.h"
#include "PhotoJournalSubsystem.h"
#include "SafariSubsystem.h"
#include "FishSpeciesData.h"
#include "Engine/Texture2D.h"
#include "Components/SceneComponent.h"
#include "SwimMovementComponent.h"
#include "SwimSettings.h"
#include "WaterAtmosphereSubsystem.h"
#include "DiveGear.h"
#include "VRSwimPawn.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "ZoneSubsystem.h"
#include "Components/PointLightComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace DiveMenuLook   // named, not anonymous: unity builds merge .cpp files, and a bare namespace leaks Margin/PanelColor into DiveSiteBoard.cpp
{
    // Pad ids stored in PadIndex
    enum EMenuButton : int32
    {
        MenuResume = 0, MenuUpgrades = 1, MenuHub = 2, MenuExit = 3, MenuGear = 4, MenuJournal = 5, MenuCharacter = 6, MenuSettings = 7,
        MenuSetBase = 70,          // + swim option index on the Settings page (0..NumFlags-1)
        MenuPresetEasy = 80, MenuPresetStandard = 81,   // Settings page: swim style presets
        MenuTabBase = 90,          // + tab on the Upgrades page (6 tabs: 90..95)
        MenuTreeMore = 96,         // Upgrades page: next page of a long branch
        MenuEquipBase = 50,        // + row on the Character page
        MenuJGoals = 40, MenuJPhotos = 41, MenuJSpecies = 42,   // journal tabs
        MenuBuyBase = 200,         // + EUpgrade (a wide range of its own, so no other id can fall inside it)
        MenuBack = 20,
        MenuDev = 30, MenuDevFly = 31, MenuDevSpeed = 32, MenuDevMax = 33, MenuDevCash = 34, MenuDevFog = 35, MenuDevBright = 36, MenuDevRough = 37,   // dev tools (testing builds only)
    };

    // One look for every panel: deep ocean body, bright accent rim
    const FLinearColor PanelColor(0.006f, 0.022f, 0.05f);
    const FColor Cyan(150, 235, 255);
    const FColor Soft(200, 212, 224);
    const FColor Green(130, 255, 170);
    const FColor Amber(255, 210, 120);
    const FColor Grey(150, 160, 170);
    const FColor Coral(255, 150, 125);

    [[maybe_unused]] const FLinearColor BtnBase(0.f, 0.14f, 0.26f);
    [[maybe_unused]] const FLinearColor BtnFill(0.02f, 0.30f, 0.55f);
    const FLinearColor BuyBase(0.02f, 0.22f, 0.08f);
    const FLinearColor BuyFill(0.04f, 0.40f, 0.14f);
    const FLinearColor DisabledBase(0.045f, 0.055f, 0.07f);
    const FLinearColor RowBack(0.02f, 0.05f, 0.09f);

    // Button looks (base, hover fill, accent strip): colour tells you what kind of button it is
    struct FStyle { FLinearColor Base; FLinearColor Fill; FLinearColor Accent; };
    const FStyle StyleGo   { FLinearColor(0.02f, 0.22f, 0.08f),  FLinearColor(0.04f, 0.40f, 0.14f), FLinearColor(0.15f, 0.90f, 0.35f) };
    const FStyle StyleGold { FLinearColor(0.26f, 0.15f, 0.0f),   FLinearColor(0.44f, 0.26f, 0.0f),  FLinearColor(1.0f, 0.72f, 0.05f) };
    const FStyle StyleGear { FLinearColor(0.0f, 0.18f, 0.18f),   FLinearColor(0.0f, 0.36f, 0.34f),  FLinearColor(0.05f, 0.90f, 0.80f) };
    const FStyle StylePurple{ FLinearColor(0.13f, 0.045f, 0.28f), FLinearColor(0.28f, 0.10f, 0.55f), FLinearColor(0.65f, 0.35f, 1.0f) };
    const FStyle StyleBlue { FLinearColor(0.0f, 0.14f, 0.28f),   FLinearColor(0.02f, 0.30f, 0.58f), FLinearColor(0.10f, 0.55f, 1.0f) };
    const FStyle StyleBack { FLinearColor(0.30f, 0.07f, 0.04f),  FLinearColor(0.55f, 0.14f, 0.08f), FLinearColor(1.0f, 0.38f, 0.22f) };
    const FStyle StyleOff  { DisabledBase,                       FLinearColor(0.09f, 0.10f, 0.12f), FLinearColor(0.25f, 0.27f, 0.30f) };

    // Character page rows: one per equipment slot (Slot = the friendly heading)
    struct FGearRow { const TCHAR* Slot; const TCHAR* Id; };
    const FGearRow GearRows[] = {
        { TEXT("Fins"), TEXT("Fins") }, { TEXT("Scooter"), TEXT("Scooter") },
        { TEXT("Air tank"), TEXT("AirTank") },
    };

    constexpr float Margin = 2.5f;
    [[maybe_unused]] constexpr float TitleSize = 5.f;
    [[maybe_unused]] constexpr float HintSize = 2.2f;
    [[maybe_unused]] constexpr float ButtonHeight = 9.f;
    [[maybe_unused]] constexpr float ButtonGap = 3.f;

    constexpr float HeaderH = 19.5f;      // title + subtitle block of every new page
    constexpr float KidTitle = 6.f;
    constexpr float KidSub = 3.f;
    constexpr float BackW = 24.f, BackH = 9.f;

    FString WithCommas(int32 N) { return FText::AsNumber(N).ToString(); }

    // +Y is the viewer's left, so a spot FromLeft cm in from the panel's left edge is at Y = W/2 - FromLeft
    float YFrom(float PanelW, float FromLeft) { return PanelW * 0.5f - FromLeft; }

    // "needs Film 2" -> "Locked: get Film 2 first"
    FString PlainLock(const FString& Reason)
    {
        FString R = Reason;
        if (R.RemoveFromStart(TEXT("needs "), ESearchCase::IgnoreCase)) return FString::Printf(TEXT("Locked: get %s first"), *R);
        return FString::Printf(TEXT("Locked: %s"), *R);
    }

    // Easy = upright, snap turns. Standard = full free swimming with every option on.
    void ApplySwimPreset(bool bEasy)
    {
        USwimSettings* Settings = USwimSettings::Get();
        const bool Want[5] = { !bEasy, true, true, true, true };
        for (int32 i = 0; i < 5; ++i)
        {
            if (Settings->GetFlag(i) != Want[i]) Settings->ToggleFlag(i);
        }
    }
}

ADiveMenu::ADiveMenu()
{
    PrimaryActorTick.bCanEverTick = false;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (CubeAsset.Succeeded()) CubeMesh = CubeAsset.Object;
    if (ShapeMat.Succeeded()) ColorMaterial = ShapeMat.Object;

    // Sits between the panel and the visitor's eyes. No inverse-square falloff and a wide radius, so the
    // middle of the panel is not much brighter than its edges. Off (hidden) until the water is deep enough.
    DarkLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("DarkLight"));
    DarkLight->SetupAttachment(Root);
    DarkLight->SetRelativeLocation(FVector(65.f, 0.f, 0.f));
    DarkLight->SetMobility(EComponentMobility::Movable);
    DarkLight->bUseInverseSquaredFalloff = false;
    DarkLight->LightFalloffExponent = 1.f;
    DarkLight->IntensityUnits = ELightUnits::Unitless;
    DarkLight->SetAttenuationRadius(260.f);
    DarkLight->SetCastShadows(false);
    DarkLight->SetLightColor(FLinearColor(1.f, 0.97f, 0.92f));
    DarkLight->SetIntensity(0.f);
    DarkLight->SetVisibility(false);
}

void ADiveMenu::BeginPlay()
{
    using namespace DiveMenuLook;
    Super::BeginPlay();
    BuildPage();

    // The torch beam glares on the panel: switch it off while the menu is open
    if (const AActor* MenuOwner = GetOwner())
    {
        if (UDiveGearComponent* Gear = MenuOwner->FindComponentByClass<UDiveGearComponent>())
        {
            bTorchWasOn = Gear->IsTorchOn();
            Gear->SetTorchOn(false);
        }
    }
    UpdateDarkLight();
    GetWorldTimerManager().SetTimer(DarkLightTimer, this, &ADiveMenu::UpdateDarkLight, 0.5f, true);
}

void ADiveMenu::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(DarkLightTimer);
    if (bTorchWasOn)
    {
        const AActor* MenuOwner = GetOwner();
        if (UDiveGearComponent* Gear = IsValid(MenuOwner) ? MenuOwner->FindComponentByClass<UDiveGearComponent>() : nullptr)
        {
            Gear->SetTorchOn(true);
        }
    }
    Super::EndPlay(EndPlayReason);
}

void ADiveMenu::UpdateDarkLight()
{
    if (!DarkLight) return;
    float Depth = 0.f;
    if (const UZoneSubsystem* Zones = GetWorld() ? GetWorld()->GetSubsystem<UZoneSubsystem>() : nullptr)
    {
        FWaterSample Sample;
        if (Zones->QueryWater(GetActorLocation(), Sample)) Depth = Sample.DepthCm;
    }
    const float Dark = FMath::Clamp((Depth - DarkLightStartDepth) / FMath::Max(DarkLightFullDepth - DarkLightStartDepth, 1.f), 0.f, 1.f);
    DarkLight->SetIntensity(DarkLightIntensity * Dark);
    DarkLight->SetVisibility(Dark > 0.f);
}

void ADiveMenu::BuildPage()
{
    using namespace DiveMenuLook;
    DiveUI::DestroyGenerated(this);
    if (Page == 1 || Page == 2) BuildTreePage();
    else if (Page == 5)         BuildCharacterPage();
    else if (Page == 4)         BuildJournalPage();
    else if (Page == 6)         BuildSettingsPage();
#if !UE_BUILD_SHIPPING
    else if (Page == 3)         BuildDevPage();
#endif
    else                        BuildMainPage();
}

void ADiveMenu::SwitchPage(int32 NewPage)
{
    using namespace DiveMenuLook;
    Page = NewPage;
    // Not inside the pad's own press event: the pad is about to be destroyed
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { BuildPage(); }));
    }
}

void ADiveMenu::AddHeader(float PanelW, float PanelH, const FString& Title, const FString& Sub, const FColor& SubColor,
                          bool bWithBack, const FLinearColor& Accent)
{
    using namespace DiveMenuLook;
    const float Top = PanelH * 0.5f;
    DiveUI::MakeFrame(this, Root, CubeMesh, ColorMaterial, PanelW, PanelH, PanelColor, Accent);
    if (bWithBack)
    {
        DiveUI::MakeText(this, Root, Title, FVector(0.6f, YFrom(PanelW, 4.f), Top - Margin - 0.6f), KidTitle, Cyan, EHTA_Left);
        DiveUI::MakeText(this, Root, Sub, FVector(0.6f, YFrom(PanelW, 4.f), Top - Margin - 0.6f - KidTitle - 3.f), KidSub, SubColor, EHTA_Left);
        AddButton(MenuBack, FVector(3.f, YFrom(PanelW, PanelW - Margin - BackW * 0.5f), Top - Margin - 0.6f - BackH * 0.5f), BackW, BackH,
                  TEXT("Back"), 4.2f, ResumeHoldSeconds, StyleBack.Base, StyleBack.Fill, StyleBack.Accent, 3.f);
    }
    else
    {
        DiveUI::MakeText(this, Root, Title, FVector(0.6f, 0.f, Top - Margin - 0.6f), KidTitle, Cyan);
        DiveUI::MakeText(this, Root, Sub, FVector(0.6f, 0.f, Top - Margin - 0.6f - KidTitle - 1.5f), KidSub, SubColor);
    }
}

UHandTouchPad* ADiveMenu::AddButton(int32 PadId, const FVector& Centre, float W, float H, const FString& Label, float LabelSize,
                                    float HoldSecs, const FLinearColor& Base, const FLinearColor& Fill, const FLinearColor& Accent, float Slack)
{
    using namespace DiveMenuLook;
    UHandTouchPad* Pad = DiveUI::MakeAccentButton(this, Root, CubeMesh, ColorMaterial, Centre, W, H, Label, LabelSize, HoldSecs, Base, Fill, Accent);
    Pad->PadIndex = PadId;
    // Forgiving: the target grows into the gap around it (neighbours still do not overlap)
    Pad->Extent.Y = W * 0.5f + Slack * 0.5f - 0.2f;
    Pad->Extent.Z = H * 0.5f + Slack * 0.5f - 0.2f;
    Pad->OnPressed.AddDynamic(this, &ADiveMenu::HandlePadPressed);
    return Pad;
}

void ADiveMenu::BuildMainPage()
{
    using namespace DiveMenuLook;
    const bool bInHub = UDiveTravelLibrary::IsInHub(this);
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);

    constexpr float MainW = 72.f;
    constexpr float ResumeH = 13.f, GridH = 12.f, GridGap = 3.f;
    constexpr float ColW = (MainW - 2.f * Margin - GridGap) * 0.5f;
#if !UE_BUILD_SHIPPING
    constexpr float DevH = 8.f;
    constexpr float DevExtra = GridGap + DevH;
#else
    constexpr float DevExtra = 0.f;
#endif
    constexpr float MainHeader = HeaderH + 8.f;       // room for the rank line and its bar
    const float Height = MainHeader + ResumeH + GridGap + 3.f * GridH + 2.f * GridGap + DevExtra + Margin + 1.f;
    const float Top = Height * 0.5f;

    const FString Sub = Progress ? FString::Printf(TEXT("You have %s points"), *WithCommas(Progress->GetBalance()))
                                 : FString(TEXT("Point and pull the trigger"));
    AddHeader(MainW, Height, TEXT("DIVE MENU"), Sub, Amber, false, FLinearColor(0.05f, 0.65f, 0.95f));
    if (Progress)
    {
        // Dive rank: title and a bar to the next one
        const FLinearColor RankColor = UProgressionSubsystem::GetRankColor(Progress->GetRankIndex());
        const float RankTop = Top - Margin - 0.6f - KidTitle - 1.5f - KidSub - 2.5f;
        DiveUI::MakeText(this, Root, FString::Printf(TEXT("Rank: %s"), *Progress->GetRankTitle().ToString()), FVector(0.6f, 0.f, RankTop), 3.4f,
                         RankColor.ToFColor(true));
        DiveUI::MakeMeter(this, Root, CubeMesh, ColorMaterial, 0.2f, 25.f, RankTop - 3.4f - 2.f, 50.f, 1.8f, Progress->GetRankProgress(), RankColor,
                          FLinearColor(0.06f, 0.08f, 0.10f));
    }

    float Z = Top - MainHeader;
    AddButton(MenuResume, FVector(3.f, 0.f, Z - ResumeH * 0.5f), MainW - 2.f * Margin, ResumeH, TEXT("Keep Diving"), 5.f, ResumeHoldSeconds,
              StyleGo.Base, StyleGo.Fill, StyleGo.Accent, GridGap);
    Z -= ResumeH + GridGap;

    struct FCell { int32 Id; const TCHAR* Label; const FStyle* Style; float Hold; };
    const FCell Cells[6] = {
        { MenuUpgrades,  TEXT("Upgrades"),      &StyleGold,   ResumeHoldSeconds },
        { MenuCharacter, TEXT("My Gear"),       &StyleGear,   ResumeHoldSeconds },
        { MenuJournal,   TEXT("My Journal"),    &StylePurple, ResumeHoldSeconds },
        { MenuSettings,  TEXT("Settings"),      &StyleBlue,   ResumeHoldSeconds },
        { MenuHub,       TEXT("Back to Start"), &StyleBlue,   HubHoldSeconds },
        { MenuExit,      TEXT("Stop Game"),     &StyleBack,   ExitHoldSeconds },
    };
    for (int32 k = 0; k < 6; ++k)
    {
        const int32 Col = k % 2;
        const int32 Row = k / 2;
        const float CellY = YFrom(MainW, Margin + ColW * 0.5f + Col * (ColW + GridGap));
        const float CellZ = Z - GridH * 0.5f - Row * (GridH + GridGap);
        const FCell& Cell = Cells[k];
        if (Cell.Id == MenuHub && bInHub)
        {
            DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(1.5f, CellY, CellZ), FVector(3.f, ColW, GridH), DisabledBase);
            DiveUI::MakeText(this, Root, TEXT("You are at the start"), FVector(3.5f, CellY, CellZ + 1.4f), 2.8f, Grey);
            continue;
        }
        AddButton(Cell.Id, FVector(3.f, CellY, CellZ), ColW, GridH, Cell.Label, 3.8f, Cell.Hold, Cell.Style->Base, Cell.Style->Fill, Cell.Style->Accent, GridGap);
    }
    Z -= 3.f * GridH + 3.f * GridGap;

#if !UE_BUILD_SHIPPING
    UHandTouchPad* DevPad = DiveUI::MakeButton(this, Root, CubeMesh, ColorMaterial, FVector(3.f, 0.f, Z - DevH * 0.5f), MainW - 2.f * Margin, DevH,
                                               TEXT("Dev Tools"), TEXT("Opening..."), 3.2f, ResumeHoldSeconds, FLinearColor(0.12f, 0.04f, 0.16f), FLinearColor(0.6f, 0.25f, 0.85f));
    DevPad->PadIndex = MenuDev;
    DevPad->Extent.Z = DevH * 0.5f + GridGap * 0.5f;
    DevPad->OnPressed.AddDynamic(this, &ADiveMenu::HandlePadPressed);
#endif
}

void ADiveMenu::BuildSettingsPage()
{
    using namespace DiveMenuLook;
    const USwimSettings* S = USwimSettings::Get();
    const bool bEasy = !S->bAdvancedSwimming;

    constexpr float SetW = 78.f;
    constexpr float PresetH = 13.f, RowH = 11.5f, RowGap = 2.f, GroupH = 6.f, NoteH = 6.f;
    constexpr int32 NumRows = 4;     // flags 1..4: the fine-tuning options (flag 5, Rough water, lives on the Dev page)
    const float Height = HeaderH + GroupH + PresetH + 1.5f + NoteH + GroupH + NumRows * RowH + (NumRows - 1) * RowGap + Margin + 1.f;
    const float Top = Height * 0.5f;

    AddHeader(SetW, Height, TEXT("SETTINGS"), TEXT("How do you like to swim?"), Amber, true, FLinearColor(0.10f, 0.55f, 1.0f));

    float Z = Top - HeaderH;
    DiveUI::MakeText(this, Root, TEXT("SWIM STYLE"), FVector(0.6f, YFrom(SetW, Margin + 1.f), Z), 3.2f, Cyan, EHTA_Left);
    Z -= GroupH;

    const float PresetW = (SetW - 2.f * Margin - 3.f) * 0.5f;
    for (int32 p = 0; p < 2; ++p)
    {
        const bool bSelected = (p == 0) == bEasy;
        const float PY = YFrom(SetW, Margin + PresetW * 0.5f + p * (PresetW + 3.f));
        AddButton(p == 0 ? MenuPresetEasy : MenuPresetStandard, FVector(3.f, PY, Z - PresetH * 0.5f), PresetW, PresetH,
                  p == 0 ? TEXT("Easy") : TEXT("Standard"), 4.6f, ResumeHoldSeconds,
                  bSelected ? StyleGo.Base : StyleBlue.Base, bSelected ? StyleGo.Fill : StyleBlue.Fill,
                  bSelected ? StyleGo.Accent : StyleBlue.Accent, 3.f);
    }
    Z -= PresetH + 1.5f;
    DiveUI::MakeText(this, Root, bEasy ? TEXT("Easy: you stay upright and turn in steps.") : TEXT("Standard: swim any way you like, like a real diver."),
                     FVector(0.6f, YFrom(SetW, Margin + 1.f), Z), 2.8f, Green, EHTA_Left);
    Z -= NoteH;

    DiveUI::MakeText(this, Root, TEXT("FINE TUNING"), FVector(0.6f, YFrom(SetW, Margin + 1.f), Z), 3.2f, Cyan, EHTA_Left);
    Z -= GroupH;

    const TCHAR* Names[NumRows] = { TEXT("Turn with the stick"), TEXT("Tip with the stick"), TEXT("Keep gliding"), TEXT("Steer with arms") };
    const TCHAR* Hints[NumRows] = { TEXT("Push the right stick to spin around."), TEXT("Push it up or down to tip over."),
                                    TEXT("You coast a little after you turn."), TEXT("Paddle just one arm to turn.") };
    for (int32 r = 0; r < NumRows; ++r, Z -= RowH + RowGap)
    {
        const int32 Flag = r + 1;
        const bool bOn = S->GetFlag(Flag);
        const float RowZ = Z - RowH * 0.5f;
        const float RowW = SetW - 2.f * Margin;
        const FLinearColor Base = bEasy ? DisabledBase : (bOn ? StyleGo.Base : StyleBlue.Base);
        const FLinearColor Fill = bOn ? StyleGo.Fill : StyleBlue.Fill;
        const FLinearColor Accent = bEasy ? StyleOff.Accent : (bOn ? StyleGo.Accent : StyleBlue.Accent);
        if (bEasy)
        {
            DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(1.5f, 0.f, RowZ), FVector(3.f, RowW, RowH), DisabledBase);
        }
        else
        {
            // No label of its own: the name, hint and ON/OFF are drawn below
            AddButton(MenuSetBase + Flag, FVector(3.f, 0.f, RowZ), RowW, RowH, FString(), 3.f, ResumeHoldSeconds, Base, Fill, Accent, RowGap);
        }
        DiveUI::MakeText(this, Root, Names[r], FVector(3.6f, YFrom(SetW, Margin + 5.f), RowZ + 4.6f), 3.4f, bEasy ? Grey : FColor::White, EHTA_Left);
        DiveUI::MakeText(this, Root, bEasy ? TEXT("Only in Standard swimming") : Hints[r], FVector(3.6f, YFrom(SetW, Margin + 5.f), RowZ - 0.4f), 2.6f,
                         bEasy ? Grey : Soft, EHTA_Left);
        if (!bEasy)
        {
            // ON / OFF switch block on the right
            constexpr float PillW = 15.f, PillH = 7.f;
            const float PillY = YFrom(SetW, SetW - Margin - 3.f - PillW * 0.5f);
            DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(3.4f, PillY, RowZ), FVector(0.6f, PillW, PillH),
                            bOn ? FLinearColor(0.15f, 0.80f, 0.35f) : FLinearColor(0.12f, 0.14f, 0.17f));
            DiveUI::MakeText(this, Root, bOn ? TEXT("ON") : TEXT("OFF"), FVector(3.9f, PillY, RowZ + 1.7f), 3.4f, bOn ? FColor(0, 40, 10) : Grey);
        }
    }
}

#if !UE_BUILD_SHIPPING
void ADiveMenu::BuildDevPage()
{
    using namespace DiveMenuLook;
    const AVRSwimPawn* Pawn = Cast<AVRSwimPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
    const USwimMovementComponent* Swim = Pawn ? Pawn->FindComponentByClass<USwimMovementComponent>() : nullptr;
    const bool bFly = Swim && Swim->IsDevFly();
    const float Spd = Swim ? Swim->GetDevFlySpeed() : 0.f;
    constexpr int32 NumButtons = 8;

    const float Height = Margin + TitleSize + 1.f + HintSize + 3.f + NumButtons * ButtonHeight + (NumButtons - 1) * ButtonGap + Margin;
    const float Top = Height * 0.5f;
    const float ButtonWidth = Width - 2.f * Margin;
    const FLinearColor DevBase(0.12f, 0.04f, 0.16f), DevFill(0.6f, 0.25f, 0.85f);

    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-1.f, 0.f, 0.f), FVector(2.f, Width, Height), PanelColor);
    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.2f, 0.f, Top - 0.6f), FVector(0.6f, Width, 1.2f), DevFill);
    DiveUI::MakeText(this, Root, TEXT("DEV TOOLS"), FVector(0.6f, 0.f, Top - Margin - 0.6f), TitleSize, FColor(200, 160, 255));
    DiveUI::MakeText(this, Root, Notice.IsEmpty() ? FString(TEXT("Testing builds only")) : Notice, FVector(0.6f, 0.f, Top - Margin - 0.6f - TitleSize - 1.f), HintSize, Notice.IsEmpty() ? Amber : NoticeColor);

    const FString FlyLabel = bFly ? TEXT("Fly: ON") : TEXT("Fly: OFF");
    const FString SpeedLabel = FString::Printf(TEXT("Fly speed: %d m/s"), FMath::RoundToInt(Spd / 100.f));
    struct FDef { FString Label; int32 Id; FLinearColor Base, Fill; };
    const FDef Defs[NumButtons] = {
        { FlyLabel,                   MenuDevFly,   bFly ? BuyBase : DevBase, bFly ? BuyFill : DevFill },
        { SpeedLabel,                 MenuDevSpeed, DevBase, DevFill },
        { TEXT("Max all upgrades"),   MenuDevMax,   DevBase, DevFill },
        { TEXT("+100,000 points"),    MenuDevCash,  DevBase, DevFill },
        { UWaterAtmosphereSubsystem::bDevNoFog ? TEXT("Fog removed: ON") : TEXT("Remove fog: OFF"), MenuDevFog, UWaterAtmosphereSubsystem::bDevNoFog ? BuyBase : DevBase, UWaterAtmosphereSubsystem::bDevNoFog ? BuyFill : DevFill },
        { UDiveGearComponent::bDevFullBright ? TEXT("Full bright: ON") : TEXT("Full bright: OFF"), MenuDevBright, UDiveGearComponent::bDevFullBright ? BuyBase : DevBase, UDiveGearComponent::bDevFullBright ? BuyFill : DevFill },
        { UWaterAtmosphereSubsystem::bRoughWater ? TEXT("Rough water: ON") : TEXT("Rough water: OFF"), MenuDevRough, UWaterAtmosphereSubsystem::bRoughWater ? BuyBase : DevBase, UWaterAtmosphereSubsystem::bRoughWater ? BuyFill : DevFill },
        { TEXT("Back"),               MenuBack,     BtnBase, BtnFill },
    };
    float Z = Top - Margin - 0.6f - TitleSize - 1.f - HintSize - 3.f - ButtonHeight * 0.5f;
    for (int32 k = 0; k < NumButtons; ++k, Z -= ButtonHeight + ButtonGap)
    {
        UHandTouchPad* Pad = DiveUI::MakeButton(this, Root, CubeMesh, ColorMaterial, FVector(3.f, 0.f, Z), ButtonWidth, ButtonHeight,
                                                Defs[k].Label, TEXT("..."), 3.2f, ResumeHoldSeconds, Defs[k].Base, Defs[k].Fill);
        Pad->PadIndex = Defs[k].Id;
        Pad->Extent.Z = ButtonHeight * 0.5f + ButtonGap * 0.5f;
        Pad->OnPressed.AddDynamic(this, &ADiveMenu::HandlePadPressed);
    }
}
#endif

void ADiveMenu::BuildTreePage()
{
    using namespace DiveMenuLook;
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);

    // Six tabs, one per branch of the tree (the order here is the order on screen). A branch shows 3 upgrades per page; each upgrade is a
    // chain of tier blocks (owned = lit in its tier colour, next = green when you can buy it). Collector is a page of milestones, earned not bought.
    constexpr int32 NumTabs = 6;
    const EUpgradeBranch TabOrder[NumTabs] = { EUpgradeBranch::Swim, EUpgradeBranch::Camera, EUpgradeBranch::Explorer,
                                               EUpgradeBranch::Breath, EUpgradeBranch::Gear, EUpgradeBranch::Collector };
    TreeBranch = FMath::Clamp(TreeBranch, 0, NumTabs - 1);
    const EUpgradeBranch Branch = TabOrder[TreeBranch];
    const bool bCollector = (Branch == EUpgradeBranch::Collector);

    constexpr float TreeW = 128.f;
    // Six tabs share the panel's inner width (1 cm gaps), so the last one never pokes past the right edge
    constexpr float TabH = 11.f, TabGap = 1.f;
    constexpr float TabPitch = (TreeW - 2.f * Margin + TabGap) / NumTabs;
    constexpr float TabW = TabPitch - TabGap;
    constexpr float RowH = 18.f, RowGap = 2.f;
    constexpr int32 RowsPerPage = 3;
    constexpr float BodyH = 64.f, PagerH = 8.f;
    constexpr float NodeW = 9.5f, NodeH = 8.5f, NodePitch = 11.5f;
    constexpr float NodesFrom = 10.f;         // from the panel's left edge to the first node's centre
    constexpr float InfoFrom = 70.f;          // left edge of the effect / price text
    const float Height = HeaderH + TabH + 3.f + BodyH + PagerH + Margin;
    const float Top = Height * 0.5f;

    FString Sub;
    FColor SubColor = Amber;
    if (!Notice.IsEmpty()) { Sub = Notice; SubColor = NoticeColor; }
    else if (Progress)
    {
        Sub = bCollector ? FString(TEXT("Complete these goals to earn points."))
                         : FString::Printf(TEXT("You have %s points. Point at a green box to buy."), *WithCommas(Progress->GetBalance()));
    }
    const FLinearColor BranchColor = Progress ? Progress->GetBranchInfo(Branch).Color : FLinearColor(0.10f, 0.55f, 1.0f);
    AddHeader(TreeW, Height, TEXT("UPGRADES"), Sub, SubColor, true, BranchColor);
    if (!Progress) return;

    // Tabs
    const float TabZ = Top - HeaderH - TabH * 0.5f;
    for (int32 t = 0; t < NumTabs; ++t)
    {
        const FUpgradeBranchInfo TabInfo = Progress->GetBranchInfo(TabOrder[t]);
        const bool bSel = (t == TreeBranch);
        const float TabY = YFrom(TreeW, Margin + TabW * 0.5f + t * TabPitch);
        const FLinearColor TabBase(TabInfo.Color.R * 0.2f, TabInfo.Color.G * 0.2f, TabInfo.Color.B * 0.2f);
        const FLinearColor TabFill(TabInfo.Color.R * 0.42f, TabInfo.Color.G * 0.42f, TabInfo.Color.B * 0.42f);
        AddButton(MenuTabBase + t, FVector(3.f, TabY, TabZ), TabW, TabH, TabInfo.ShortName.ToString(), 3.0f, ResumeHoldSeconds,
                  bSel ? TabFill : TabBase, TabFill, TabInfo.Color, 1.f);
        if (bSel) DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.4f, TabY, TabZ - TabH * 0.5f - 0.8f), FVector(0.6f, TabW, 1.2f), TabInfo.Color);
    }

    const float BodyTop = Top - HeaderH - TabH - 3.f;

    if (bCollector)
    {
        // Milestones in three columns (fish, photos, photo goals), five each
        const TCHAR* Heads[3] = { TEXT("Fish found"), TEXT("Photos taken"), TEXT("Photo goals") };
        constexpr float ColWidth = 40.f, ColPitch = 41.5f, CellH = 11.5f;
        const int32 Count = UProgressionSubsystem::GetMilestoneCount();
        for (int32 c = 0; c < 3; ++c)
        {
            const float ColLeft = Margin + 1.f + c * ColPitch;
            DiveUI::MakeText(this, Root, Heads[c], FVector(0.6f, YFrom(TreeW, ColLeft), BodyTop), 3.2f, Amber, EHTA_Left);
            int32 Cell = 0;
            for (int32 m = 0; m < Count; ++m)
            {
                const FCollectorMilestoneInfo Info = Progress->GetMilestoneInfo(m);
                if (Info.Metric != c || Cell >= 5) continue;
                const float CellTop = BodyTop - 5.5f - Cell * CellH;
                ++Cell;
                const float Frac = Info.Target > 0 ? FMath::Clamp(float(Info.Current) / float(Info.Target), 0.f, 1.f) : 1.f;
                DiveUI::MakeText(this, Root, Info.Name.ToString().Left(24), FVector(0.6f, YFrom(TreeW, ColLeft), CellTop), 2.6f,
                                 Info.bClaimed ? Amber : FColor::White, EHTA_Left);
                DiveUI::MakeMeter(this, Root, CubeMesh, ColorMaterial, 0.2f, YFrom(TreeW, ColLeft), CellTop - 5.6f, 22.f, 1.6f, Info.bClaimed ? 1.f : Frac,
                                  Info.bClaimed ? FLinearColor(1.0f, 0.72f, 0.05f) : FLinearColor(0.15f, 0.85f, 0.35f), FLinearColor(0.06f, 0.08f, 0.10f));
                DiveUI::MakeText(this, Root, Info.bClaimed ? FString(TEXT("Done")) : FString::Printf(TEXT("%d / %d"), Info.Current, Info.Target),
                                 FVector(0.6f, YFrom(TreeW, ColLeft + 24.f), CellTop - 3.8f), 2.5f, Info.bClaimed ? Amber : Soft, EHTA_Left);
                DiveUI::MakeText(this, Root, FString::Printf(TEXT("+%s points"), *WithCommas(Info.RewardPoints)),
                                 FVector(0.6f, YFrom(TreeW, ColLeft), CellTop - 7.2f), 2.5f, Info.bClaimed ? Grey : Green, EHTA_Left);
            }
        }
        return;
    }

    const int32 NumUpgrades = UProgressionSubsystem::GetBranchUpgradeCount(Branch);
    const int32 NumPages = FMath::Max(1, FMath::DivideAndRoundUp(NumUpgrades, RowsPerPage));
    if (TreePage < 0 || TreePage >= NumPages) TreePage = 0;

    float Z = BodyTop;
    for (int32 r = 0; r < RowsPerPage; ++r, Z -= RowH + RowGap)
    {
        const int32 UpgradeIndex = TreePage * RowsPerPage + r;
        if (UpgradeIndex >= NumUpgrades) break;
        const EUpgrade U = UProgressionSubsystem::GetBranchUpgrade(Branch, UpgradeIndex);
        const FUpgradeInfo Info = Progress->GetUpgradeInfo(U);
        const float RowTop = Z;
        const float RowZ = RowTop - RowH * 0.5f;

        DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.1f, 0.f, RowZ), FVector(0.4f, TreeW - 2.f * Margin, RowH), RowBack);
        DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.3f, YFrom(TreeW, Margin + 0.8f), RowZ), FVector(0.5f, 1.6f, RowH), Info.IconColor);
        const FColor NameColor = FLinearColor(FMath::Lerp(Info.IconColor.R, 1.f, 0.5f), FMath::Lerp(Info.IconColor.G, 1.f, 0.5f), FMath::Lerp(Info.IconColor.B, 1.f, 0.5f)).ToFColor(true);
        DiveUI::MakeText(this, Root, Info.Name.ToString(), FVector(0.8f, YFrom(TreeW, Margin + 5.f), RowTop - 1.2f), 3.8f, NameColor, EHTA_Left);
        DiveUI::MakeText(this, Root, DiveUI::Wrap(Info.Description.ToString(), 52), FVector(0.8f, YFrom(TreeW, 52.f), RowTop - 1.4f), 2.5f, Soft, EHTA_Left);

        const float NodeZ = RowTop - 6.8f - NodeH * 0.5f;
        for (int32 t = 0; t < Info.MaxTier; ++t)
        {
            const float NodeY = YFrom(TreeW, NodesFrom + t * NodePitch);
            const FString NodeLabel = UProgressionSubsystem::GetLevelLabel(U, t).ToString();
            // Shrink a long label so it stays inside its block (rendered glyphs are about 0.45 x size wide)
            const float NodeLabelSize = FMath::Min(2.8f, (NodeW - 1.5f) / (0.45f * FMath::Max(1, NodeLabel.Len())));
            if (t < Info.Tier)
            {
                // Owned: lit in the tier colour (yellow, blue, purple)
                DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(1.5f, NodeY, NodeZ), FVector(3.f, NodeW, NodeH), UProgressionSubsystem::GetTierColor(U, t + 1) * 0.8f);
                DiveUI::MakeText(this, Root, NodeLabel, FVector(3.5f, NodeY, NodeZ + 1.5f), NodeLabelSize, FColor::White);
            }
            else if (t == Info.Tier && Info.bCanBuy)
            {
                UHandTouchPad* Pad = DiveUI::MakeButton(this, Root, CubeMesh, ColorMaterial, FVector(3.f, NodeY, NodeZ), NodeW, NodeH, NodeLabel,
                                                        TEXT("Buying"), NodeLabelSize, 0.8f, BuyBase, BuyFill);
                Pad->PadIndex = MenuBuyBase + static_cast<int32>(U);
                Pad->Extent.Y = NodeW * 0.5f + 0.8f;
                Pad->Extent.Z = NodeH * 0.5f + 1.5f;
                Pad->OnPressed.AddDynamic(this, &ADiveMenu::HandlePadPressed);
                // A bright rim so the box you can buy stands out from the greyed ones
                DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.6f, NodeY, NodeZ), FVector(0.4f, NodeW + 1.6f, NodeH + 1.6f), FLinearColor(0.15f, 0.90f, 0.35f));
            }
            else
            {
                DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(1.5f, NodeY, NodeZ), FVector(3.f, NodeW, NodeH), DisabledBase);
                DiveUI::MakeText(this, Root, NodeLabel, FVector(3.5f, NodeY, NodeZ + 1.5f), NodeLabelSize, Grey);
            }
        }

        // What the next tier does, and its price or why it is locked
        FString Effect;
        FString Status;
        FColor StatusColor = Grey;
        if (Info.bMaxed)                 { Status = TEXT("All done"); StatusColor = Amber; }
        else
        {
            Effect = DiveUI::Wrap(Info.NextEffect.ToString(), 44);
            if (Info.bLocked)            { Status = DiveUI::Wrap(PlainLock(Info.LockReason), 40); StatusColor = Coral; }
            else if (Info.bCanBuy)       { Status = FString::Printf(TEXT("Buy: %s points"), *WithCommas(Info.NextCost)); StatusColor = Green; }
            else                         { Status = FString::Printf(TEXT("Need %s more points"), *WithCommas(FMath::Max(1, Info.NextCost - Progress->GetBalance()))); StatusColor = Soft; }
        }
        DiveUI::MakeText(this, Root, Effect, FVector(0.8f, YFrom(TreeW, InfoFrom), RowTop - 7.f), 2.7f, Soft, EHTA_Left);
        DiveUI::MakeText(this, Root, Status, FVector(0.8f, YFrom(TreeW, InfoFrom), RowTop - 12.8f), 3.0f, StatusColor, EHTA_Left);
    }

    // Bottom row: a page button when the branch has more than three upgrades, or a pointer to the shop
    const float PagerZ = -Top + Margin + PagerH * 0.5f;
    if (NumPages > 1)
    {
        AddButton(MenuTreeMore, FVector(3.f, YFrom(TreeW, TreeW - Margin - 22.f), PagerZ), 44.f, PagerH,
                  FString::Printf(TEXT("More upgrades (%d/%d)"), TreePage + 1, NumPages), 3.2f, ResumeHoldSeconds,
                  StyleBlue.Base, StyleBlue.Fill, StyleBlue.Accent, 2.f);
    }
    else if (Branch == EUpgradeBranch::Gear)
    {
        DiveUI::MakeText(this, Root, TEXT("More gear is for sale at the Dive Shop."), FVector(0.6f, YFrom(TreeW, Margin + 1.f), PagerZ + 2.f), 3.0f, Amber, EHTA_Left);
    }
}

void ADiveMenu::BuildCharacterPage()
{
    using namespace DiveMenuLook;
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    constexpr float CW = 76.f, RowPitch = 15.f;
    constexpr int32 NumRows = UE_ARRAY_COUNT(GearRows);
    const float Height = HeaderH + NumRows * RowPitch + 9.f + Margin;
    const float Top = Height * 0.5f;

    AddHeader(CW, Height, TEXT("MY GEAR"), Notice.IsEmpty() ? FString(TEXT("Put on what you want to use")) : Notice,
              Notice.IsEmpty() ? Amber : NoticeColor, true, FLinearColor(0.05f, 0.90f, 0.80f));

    float Z = Top - HeaderH;
    for (int32 i = 0; i < NumRows; ++i, Z -= RowPitch)
    {
        const FName Id(GearRows[i].Id);
        const bool bOwned = Progress && Progress->Owns(Id);
        const bool bOn = Progress && Progress->IsEquipped(Id);
        FString Name = TEXT("Nothing on");
        if (bOn)
        {
            Name = Progress->GetShopName(Id);
            if (Id == SupplyItems::AirTank)
            {
                Name = FString::Printf(TEXT("Air tank %s"), *UProgressionSubsystem::GetLevelLabel(EUpgrade::Tank, Progress->GetLevel(EUpgrade::Tank) - 1).ToString());
            }
            if (Id == SupplyItems::Fins || Id == SupplyItems::Scooter)   // the label above is the next tier: show the one owned
            {
                const EUpgrade U = Id == SupplyItems::Fins ? EUpgrade::Fins : EUpgrade::Scooter;
                Name = FString::Printf(TEXT("%s %s"), Id == SupplyItems::Fins ? TEXT("Fins") : TEXT("Scooter"),
                                       Progress->GetLevel(U) > 1 || Id == SupplyItems::Fins ? *UProgressionSubsystem::GetLevelLabel(U, Progress->GetLevel(U) - 1).ToString() : TEXT(""));
            }
        }
        const float RowZ = Z - RowPitch * 0.5f + 1.f;
        DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.1f, 0.f, RowZ), FVector(0.4f, CW - 2.f * Margin, RowPitch - 2.f), RowBack);
        DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.3f, YFrom(CW, Margin + 0.8f), RowZ), FVector(0.5f, 1.6f, RowPitch - 2.f),
                        bOn ? FLinearColor(0.15f, 0.90f, 0.35f) : FLinearColor(0.25f, 0.27f, 0.30f));
        DiveUI::MakeText(this, Root, GearRows[i].Slot, FVector(0.8f, YFrom(CW, Margin + 5.f), RowZ + 5.2f), 2.8f, Amber, EHTA_Left);
        if (bOwned)
        {
            DiveUI::MakeText(this, Root, Name, FVector(0.8f, YFrom(CW, Margin + 5.f), RowZ + 1.2f), 3.8f, bOn ? Green : Grey, EHTA_Left);
            AddButton(MenuEquipBase + i, FVector(3.f, YFrom(CW, CW - Margin - 2.f - 14.f), RowZ), 28.f, 10.f, bOn ? TEXT("Take off") : TEXT("Put on"), 3.6f, 0.4f,
                      bOn ? StyleBlue.Base : StyleGo.Base, bOn ? StyleBlue.Fill : StyleGo.Fill, bOn ? StyleBlue.Accent : StyleGo.Accent, 2.f);
        }
        else
        {
            DiveUI::MakeText(this, Root, TEXT("Not yet. Buy it in Upgrades."), FVector(0.8f, YFrom(CW, Margin + 5.f), RowZ + 1.2f), 3.0f, Grey, EHTA_Left);
        }
    }
    if (Progress)
    {
        DiveUI::MakeText(this, Root, FString::Printf(TEXT("Backpack spots used: %d of %d"), Progress->GetUsedSlots(), Progress->GetOpenSlotCount()),
                         FVector(0.6f, YFrom(CW, Margin + 2.f), Z + 1.f), 3.2f, Amber, EHTA_Left);
    }
}

void ADiveMenu::BuildJournalPage()
{
    using namespace DiveMenuLook;
    UPhotoJournalSubsystem* Journal = UPhotoJournalSubsystem::Get(this);
    const USafariSubsystem* Safari = GetWorld() ? GetWorld()->GetSubsystem<USafariSubsystem>() : nullptr;

    constexpr float JW = 110.f, JH = 92.f;
    const float Top = JH * 0.5f;

    AddHeader(JW, JH, TEXT("MY JOURNAL"), TEXT("Your dives and the fish you found"), Amber, true, FLinearColor(0.65f, 0.35f, 1.0f));

    // Tabs along the top of the body
    const TCHAR* TabNames[3] = { TEXT("Goals"), TEXT("Pictures"), TEXT("Fish") };
    const int32 TabIds[3] = { MenuJGoals, MenuJPhotos, MenuJSpecies };
    constexpr float TabW = 28.f, TabH = 10.f;
    const float TabZ = Top - HeaderH - TabH * 0.5f;
    for (int32 t = 0; t < 3; ++t)
    {
        const bool bOn = (t == JournalTab);
        AddButton(TabIds[t], FVector(3.f, YFrom(JW, Margin + TabW * 0.5f + t * (TabW + 2.f)), TabZ), TabW, TabH, TabNames[t], 3.8f, 0.3f,
                  bOn ? StylePurple.Fill : StylePurple.Base, StylePurple.Fill, StylePurple.Accent, 1.5f);
    }

    const float BodyTop = TabZ - TabH * 0.5f - 4.f;
    const float LeftY = YFrom(JW, Margin + 2.f);
    TArray<FFieldGuideEntry> Guide;
    if (Journal) Guide = Journal->GetFieldGuide();

    if (JournalTab == 0)
    {
        FString Stats;
        if (Journal)
        {
            Stats = FString::Printf(TEXT("Total points: %s\nPhotos taken: %d\nFish found: %d of %d\nGoals done: %d"),
                                    *WithCommas(Journal->GetTotalScore()), Journal->GetPhotosTaken(),
                                    Journal->GetDiscoveredCount(), Guide.Num(), Journal->GetGoalsCompleted());
        }
        DiveUI::MakeText(this, Root, Stats, FVector(0.6f, LeftY, BodyTop), 3.0f, Amber, EHTA_Left);
        FString Goals = TEXT("TODAY'S PHOTO GOALS\n");
        if (Safari && Safari->GetGoals().Num() > 0) Goals += DiveUI::Wrap(Safari->BuildGoalsText(), 46);
        else                                        Goals += TEXT("Go on a dive to get new goals.");
        DiveUI::MakeText(this, Root, Goals, FVector(0.6f, LeftY, BodyTop - 24.f), 2.7f, Soft, EHTA_Left);
    }
    else if (JournalTab == 1)
    {
        // Best pictures: the highest scoring species shots, the top one shown as a photo
        TArray<FFieldGuideEntry> Shots = Guide.FilterByPredicate([](const FFieldGuideEntry& E) { return E.bDiscovered && E.BestScore > 0; });
        Shots.Sort([](const FFieldGuideEntry& A, const FFieldGuideEntry& B) { return A.BestScore > B.BestScore; });
        if (Shots.Num() == 0)
        {
            DiveUI::MakeText(this, Root, TEXT("No pictures yet.\nTake a photo of a fish."), FVector(0.6f, LeftY, BodyTop), 3.2f, Grey, EHTA_Left);
        }
        FString Lines;
        for (int32 i = 0; i < Shots.Num() && i < 8; ++i)
        {
            Lines += FString::Printf(TEXT("%d. %s   %s\n"), i + 1, *Shots[i].Species->GetLabel(), *WithCommas(Shots[i].BestScore));
        }
        DiveUI::MakeText(this, Root, Lines, FVector(0.6f, LeftY, BodyTop), 2.8f, Amber, EHTA_Left);
        if (Shots.Num() > 0 && Journal)
        {
            static UStaticMesh* PlaneMesh = nullptr;
            static UMaterialInterface* PicMat = nullptr;
            if (!PlaneMesh) PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
            if (!PicMat) PicMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/UI/DiveSites/M_BoardPicture.M_BoardPicture"));
            if (UTexture2D* Tex = Journal->LoadBestPhoto(Shots[0].Species))
            {
                const float PW = 40.f, PH = 40.f * 0.5625f;
                DiveUI::MakePicture(this, Root, PlaneMesh, PicMat, TEXT("Picture"), Tex,
                                    FVector(0.8f, YFrom(JW, JW - Margin - PW * 0.5f), BodyTop - PH * 0.5f), PW, PH, FRotator(-90.f, 0.f, 0.f));
                DiveUI::MakeText(this, Root, FString::Printf(TEXT("Best: %s"), *Shots[0].Species->GetLabel()),
                                 FVector(0.6f, YFrom(JW, JW - Margin - PW * 0.5f), BodyTop - PH - 1.5f), 2.6f, Cyan);
            }
        }
    }
    else
    {
        // Fish list in three columns: found ones with their best score, others as ???
        constexpr int32 NumCols = 3;
        constexpr int32 PerCol = 13;
        FString Col[NumCols];
        for (int32 i = 0; i < Guide.Num() && i < PerCol * NumCols; ++i)
        {
            const FFieldGuideEntry& E = Guide[i];
            Col[i / PerCol] += E.bDiscovered
                ? FString::Printf(TEXT("[x] %s  %s\n"), *E.Species->GetLabel(), *WithCommas(E.BestScore))
                : FString(TEXT("[ ] ???\n"));
        }
        for (int32 c = 0; c < NumCols; ++c)
        {
            DiveUI::MakeText(this, Root, Col[c], FVector(0.6f, YFrom(JW, Margin + 2.f + c * 35.f), BodyTop), 2.5f, Green, EHTA_Left);
        }
        if (Guide.Num() > PerCol * NumCols) DiveUI::MakeText(this, Root, FString::Printf(TEXT("+%d more"), Guide.Num() - PerCol * NumCols), FVector(0.6f, 0.f, -Top + 7.f), 2.6f, Grey);
    }
}

void ADiveMenu::HandlePadPressed(UHandTouchPad* Pad)
{
    using namespace DiveMenuLook;
    if (!Pad) return;
    const int32 Id = Pad->PadIndex;

    if (Id >= MenuBuyBase && Id < MenuBuyBase + static_cast<int32>(EUpgrade::Count))
    {
        const EUpgrade U = static_cast<EUpgrade>(Id - MenuBuyBase);
        if (UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this))
        {
            if (Progress->Buy(U))
            {
                Notice = UProgressionSubsystem::IsGear(U)
                    ? FString::Printf(TEXT("You got %s."), *Progress->GetItemLabel(U).ToString())
                    : FString::Printf(TEXT("%s is now level %d."), *UProgressionSubsystem::GetUpgradeName(U).ToString(), Progress->GetLevel(U));
                NoticeColor = Green;
                if (U == EUpgrade::Film || U == EUpgrade::Breath) Notice += TEXT(" (next dive)");
            }
            else
            {
                Notice = TEXT("Not enough points yet");
                NoticeColor = Coral;
            }
        }
        SwitchPage(1);
        return;
    }

    if (Id == MenuTreeMore)
    {
        ++TreePage;     // wraps back to the first page in BuildTreePage
        SwitchPage(1);
        return;
    }

    if (Id >= MenuTabBase && Id < MenuTabBase + 6)
    {
        TreeBranch = Id - MenuTabBase;
        TreePage = 0;
        Notice.Reset();
        SwitchPage(1);
        return;
    }

#if !UE_BUILD_SHIPPING
    if (Id >= MenuDev && Id <= MenuDevRough)
    {
        AVRSwimPawn* Pawn = Cast<AVRSwimPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
        USwimMovementComponent* Swim = Pawn ? Pawn->FindComponentByClass<USwimMovementComponent>() : nullptr;
        UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
        Notice.Reset();
        switch (Id)
        {
        case MenuDevFly:   if (Swim) { Swim->SetDevFly(!Swim->IsDevFly()); Notice = Swim->IsDevFly() ? TEXT("Fly on: left stick flies where you look") : TEXT("Fly off"); NoticeColor = Green; } break;
        case MenuDevSpeed: if (Swim) { Swim->CycleDevFlySpeed(); } break;
        case MenuDevMax:   if (Progress) { Progress->DebugMaxAll(); Notice = TEXT("All upgrades maxed, all sites open"); NoticeColor = Green; } break;
        case MenuDevCash:  if (Progress) { Progress->DebugGive(100000); Notice = TEXT("+100,000 points"); NoticeColor = Green; } break;
        case MenuDevFog:    UWaterAtmosphereSubsystem::bDevNoFog = !UWaterAtmosphereSubsystem::bDevNoFog; Notice = UWaterAtmosphereSubsystem::bDevNoFog ? TEXT("Fog removed") : TEXT("Fog back"); NoticeColor = Green; break;
        case MenuDevRough:  USwimSettings::Get()->ToggleFlag(5); Notice = UWaterAtmosphereSubsystem::bRoughWater ? TEXT("Rough water: dark, thick, big swell, currents") : TEXT("Calm water"); NoticeColor = Green; break;
        case MenuDevBright: UDiveGearComponent::bDevFullBright = !UDiveGearComponent::bDevFullBright; Notice = UDiveGearComponent::bDevFullBright ? TEXT("Full bright on") : TEXT("Full bright off"); NoticeColor = Green; break;
        default: break;
        }
        SwitchPage(3);
        return;
    }
#endif

    if (Id == MenuPresetEasy || Id == MenuPresetStandard)
    {
        ApplySwimPreset(Id == MenuPresetEasy);
        SwitchPage(6);
        return;
    }

    if (Id >= MenuSetBase && Id < MenuSetBase + USwimSettings::NumFlags)
    {
        USwimSettings::Get()->ToggleFlag(Id - MenuSetBase);
        SwitchPage(6);
        return;
    }

    if (Id >= MenuEquipBase && Id < MenuEquipBase + static_cast<int32>(UE_ARRAY_COUNT(GearRows)))
    {
        if (UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this))
        {
            const FName Item(GearRows[Id - MenuEquipBase].Id);
            Notice.Reset();
            if (!Progress->SetEquipped(Item, !Progress->IsEquipped(Item)))
            {
                Notice = TEXT("Take something else off first");
                NoticeColor = Coral;
            }
        }
        SwitchPage(5);
        return;
    }

    switch (Id)
    {
    case MenuCharacter: Notice.Reset(); SwitchPage(5); break;
    case MenuSettings:  Notice.Reset(); SwitchPage(6); break;
    case MenuResume:   Close(); break;
    case MenuUpgrades:
    {
        Notice.Reset();
        TreePage = 0;
        if (UProgressionSubsystem* Prog = UProgressionSubsystem::Get(this))
        {
            // Pay out any milestone reached since last time
            TArray<FString> MilestoneNames;
            const int32 Paid = Prog->ClaimReadyMilestones(&MilestoneNames);
            if (Paid > 0)
            {
                Notice = FString::Printf(TEXT("Milestone: %s  +%d points"), MilestoneNames.Num() > 0 ? *MilestoneNames[0] : TEXT("Nice work"), Paid);
                NoticeColor = Amber;
            }
        }
        SwitchPage(1);
        break;
    }
    case MenuJournal:  Notice.Reset(); JournalTab = 0; SwitchPage(4); break;
    case MenuJGoals:   JournalTab = 0; SwitchPage(4); break;
    case MenuJPhotos:  JournalTab = 1; SwitchPage(4); break;
    case MenuJSpecies: JournalTab = 2; SwitchPage(4); break;
    case MenuBack:     Notice.Reset(); SwitchPage(0); break;
#if !UE_BUILD_SHIPPING
    case MenuDev:      Notice.Reset(); SwitchPage(3); break;
#endif
    case MenuHub:      UDiveTravelLibrary::ReturnToHub(this); break;
    case MenuExit:     UDiveTravelLibrary::QuitGame(this); break;
    default: break;
    }
}

void ADiveMenu::Close()
{
    using namespace DiveMenuLook;
    Destroy();
}

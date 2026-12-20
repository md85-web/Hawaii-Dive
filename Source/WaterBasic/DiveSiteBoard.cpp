#include "DiveSiteBoard.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "DiveTravel.h"
#include "DiveUIBuild.h"
#include "HandTouchPad.h"
#include "ProgressionSubsystem.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogDiveSiteBoard, Log, All);

namespace SiteBoardLook
{
    const FLinearColor PanelColor(0.006f, 0.022f, 0.05f);
    const FLinearColor FrameColor(0.03f, 0.04f, 0.06f);
    const FColor TitleColor(160, 240, 255);
    const FColor TaglineColor(255, 225, 150);
    const FColor BodyColor(240, 244, 248);
    const FLinearColor TrackColor(0.06f, 0.08f, 0.10f);
    constexpr float FrontX = 0.6f;     // text and pictures sit just in front of the panel face (X = 0)
    constexpr float Gap = 4.f;
    constexpr float Margin = 2.f;

    // Kid-friendly card text per site letter (shown instead of the long adult description, so it also fixes boards saved with old text).
    // Depth and Skill are 1..3 (meter and word).
    struct FKidSite { const TCHAR* Letter; const TCHAR* Tag; const TCHAR* Blurb; int32 Depth; int32 Skill; FLinearColor Badge; };
    const FKidSite KidSites[] = {
        { TEXT("A"), TEXT("Shore dive"),  TEXT("A deep dive from the beach. Look for coral, rocks and sandy paths."), 3, 2, FLinearColor(1.0f, 0.55f, 0.1f) },
        { TEXT("B"), TEXT("Start here!"), TEXT("Calm and shallow, close to the shore. A great first dive!"),            1, 1, FLinearColor(0.15f, 0.85f, 0.35f) },
        { TEXT("C"), TEXT("Shore dive"),  TEXT("Ridges of coral with sandy lanes in between. Twisty and fun!"),         2, 3, FLinearColor(0.65f, 0.35f, 1.0f) },
        { TEXT("D"), TEXT("Boat dive"),   TEXT("A reef inside the harbor wall. Lots of fish to find!"),                 1, 2, FLinearColor(0.10f, 0.55f, 1.0f) },
    };
    const TCHAR* DepthWords[3] = { TEXT("Shallow"), TEXT("Medium"), TEXT("Deep") };
    const TCHAR* SkillWords[3] = { TEXT("Easy"), TEXT("Medium"), TEXT("Tricky") };

    FLinearColor LevelColor(int32 Level)
    {
        if (Level <= 1) return FLinearColor(0.15f, 0.85f, 0.35f);
        if (Level == 2) return FLinearColor(1.0f, 0.75f, 0.1f);
        return FLinearColor(1.0f, 0.40f, 0.20f);
    }
}

ADiveSiteBoard::ADiveSiteBoard()
{
    PrimaryActorTick.bCanEverTick = false;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneAsset(TEXT("/Engine/BasicShapes/Plane.Plane"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> PicMat(TEXT("/Game/UI/DiveSites/M_BoardPicture.M_BoardPicture"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> Overview(TEXT("/Game/UI/DiveSites/T_Sites_Overview.T_Sites_Overview"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> PicA(TEXT("/Game/UI/DiveSites/T_Site_A_Carlsmith.T_Site_A_Carlsmith"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> PicB(TEXT("/Game/UI/DiveSites/T_Site_B_Onekahakaha.T_Site_B_Onekahakaha"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> PicC(TEXT("/Game/UI/DiveSites/T_Site_C_PuhiBay.T_Site_C_PuhiBay"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> PicD(TEXT("/Game/UI/DiveSites/T_Site_D_BlondeReef.T_Site_D_BlondeReef"));

    if (CubeAsset.Succeeded()) CubeMesh = CubeAsset.Object;
    if (PlaneAsset.Succeeded()) PlaneMesh = PlaneAsset.Object;
    if (ShapeMat.Succeeded()) ColorMaterial = ShapeMat.Object;
    if (PicMat.Succeeded()) PictureMaterial = PicMat.Object;
    if (Overview.Succeeded()) OverviewPicture = Overview.Object;

    // The four dive sites (text from the site notes: NOAA lidar + benthic habitat data)
    auto AddSite = [this](const TCHAR* Letter, const TCHAR* Name, const TCHAR* Tagline, const TCHAR* Description,
                          UTexture2D* Picture, const TCHAR* LevelPath)
    {
        FDiveSiteInfo& S = Sites.AddDefaulted_GetRef();
        S.Letter = Letter;
        S.Name = Name;
        S.Tagline = Tagline;
        S.Description = Description;
        S.Picture = Picture;
        S.Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(LevelPath));
    };
    AddSite(TEXT("A"), TEXT("Carlsmith / Four Mile"), TEXT("Deepest site - shore dive"),
            TEXT("Coral on rock and boulders, cut by sand channels. A beach-park shoreline runs along the south edge."),
            PicA.Object, TEXT("/Game/Levels/DiveSite/L_Site_A_Carlsmith.L_Site_A_Carlsmith"));
    AddSite(TEXT("B"), TEXT("Onekahakaha"), TEXT("Easiest site - start here"),
            TEXT("A shallow rocky shoreline with macroalgae and coral. Calm and close to shore: the beginner's site."),
            PicB.Object, TEXT("/Game/Levels/DiveSite/L_Site_B_Onekahakaha.L_Site_B_Onekahakaha"));
    AddSite(TEXT("C"), TEXT("Puhi Bay / Keaukaha"), TEXT("Roughest terrain - shore dive"),
            TEXT("Spur-and-groove coral: ridges of reef with sandy grooves between them, and a turf patch by the shore."),
            PicC.Object, TEXT("/Game/Levels/DiveSite/L_Site_C_PuhiBay.L_Site_C_PuhiBay"));
    AddSite(TEXT("D"), TEXT("Blonde Reef"), TEXT("Inside the breakwater - boat dive"),
            TEXT("A reef flat of macroalgae, turf and coral on pavement, with mud at the inner edge and the breakwater wall to the north-east."),
            PicD.Object, TEXT("/Game/Levels/DiveSite/L_Site_D_BlondeReef.L_Site_D_BlondeReef"));
}

void ADiveSiteBoard::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Rebuild();
}

void ADiveSiteBoard::BeginPlay()
{
    Super::BeginPlay();
    // Generated parts are transient (never saved), so build them for play
    Rebuild();
}

void ADiveSiteBoard::Rebuild()
{
    using namespace SiteBoardLook;
    DiveUI::DestroyGenerated(this);

    const int32 Count = Sites.Num();
    const int32 Cols = FMath::Max(1, Columns);
    const int32 Rows = FMath::Max(1, FMath::DivideAndRoundUp(Count, Cols));
    const float GridWidth = Cols * PanelWidth + (Cols - 1) * Gap;
    const float GridTop = BottomHeight + Rows * PanelHeight + (Rows - 1) * Gap;

    // ---- Panels: column 0 on the visitor's left (+Y), row 0 at the top ----
    for (int32 i = 0; i < Count; ++i)
    {
        const int32 Col = i % Cols;
        const int32 Row = i / Cols;
        const FVector Centre(0.f,
                             GridWidth * 0.5f - PanelWidth * 0.5f - Col * (PanelWidth + Gap),
                             GridTop - PanelHeight * 0.5f - Row * (PanelHeight + Gap));
        BuildPanel(i, Centre);
    }

    // ---- Header: title, instructions, map of the bay ----
    float MapHeight = 0.f;
    const float MapWidth = GridWidth * 0.75f;
    if (OverviewPicture)
    {
        const float Aspect = (OverviewPicture->GetSizeX() > 0 && OverviewPicture->GetSizeY() > 0)
            ? float(OverviewPicture->GetSizeX()) / float(OverviewPicture->GetSizeY()) : 2.25f;
        MapHeight = MapWidth / Aspect;
    }
    const float MapBottom = GridTop + Gap;
    const float MapTop = MapBottom + MapHeight;
    const float InstrSize = 4.f;
    const float TitleSize = 8.f;
    const float InstrTop = MapTop + 1.5f + InstrSize;
    const float TitleTop = InstrTop + 1.5f + TitleSize;
    const float HeaderTop = TitleTop + Margin;

    if (OverviewPicture)
    {
        DiveUI::MakePicture(this, Root, PlaneMesh, PictureMaterial, PictureParameter, OverviewPicture,
                            FVector(FrontX, 0.f, MapBottom + MapHeight * 0.5f), MapWidth, MapHeight, PictureRotation);
    }
    // Boards saved with the old wording get the kid wording too
    const FString ShownInstructions = Instructions == TEXT("Hold your hand on a DIVE button to go there") ? FString(TEXT("Point at DIVE and pull the trigger")) : Instructions;
    const FString ShownTitle = Title == TEXT("CHOOSE YOUR DIVE SITE") ? FString(TEXT("PICK A DIVE SITE!")) : Title;
    DiveUI::MakeText(this, Root, ShownInstructions, FVector(FrontX, 0.f, InstrTop), InstrSize, TaglineColor);
    DiveUI::MakeText(this, Root, ShownTitle, FVector(FrontX, 0.f, TitleTop), TitleSize, TitleColor);

    // One dark backing behind the header, and a frame behind everything
    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-1.f, 0.f, (MapBottom - Margin + HeaderTop) * 0.5f),
                    FVector(2.f, GridWidth, HeaderTop - MapBottom + Margin), PanelColor);
    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-3.f, 0.f, (BottomHeight - Margin + HeaderTop + Margin) * 0.5f),
                    FVector(2.f, GridWidth + 2.f * Margin, HeaderTop - BottomHeight + 3.f * Margin), FrameColor);

    // Two legs down to the ground
    if (BottomHeight > Margin)
    {
        const float LegHeight = BottomHeight - Margin;
        for (const float Side : { 1.f, -1.f })
        {
            DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-3.f, Side * (GridWidth * 0.5f - 12.f), LegHeight * 0.5f),
                            FVector(6.f, 6.f, LegHeight), FrameColor);
        }
    }
}

void ADiveSiteBoard::BuildPanel(int32 Index, const FVector& Centre)
{
    using namespace SiteBoardLook;
    const FDiveSiteInfo& Site = Sites[Index];
    const float W = PanelWidth;
    const float H = PanelHeight;
    const float Top = Centre.Z + H * 0.5f;
    const float LeftY = Centre.Y + W * 0.5f - Margin;       // visitor's left edge, inside the margin

    // Kid card text, found by site letter
    const FKidSite* Kid = nullptr;
    for (const FKidSite& K : KidSites)
    {
        if (Site.Letter.Equals(K.Letter, ESearchCase::IgnoreCase)) { Kid = &K; break; }
    }

    const FLinearColor BadgeColor = Kid ? Kid->Badge : FLinearColor(0.10f, 0.55f, 1.0f);
    // Panel: coloured rim, dark body, bright rule along the top
    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-1.6f, Centre.Y, Centre.Z), FVector(2.f, W + 2.4f, H + 2.4f), BadgeColor * 0.55f);
    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-1.f, Centre.Y, Centre.Z), FVector(2.f, W, H), PanelColor);
    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.2f, Centre.Y, Top - 0.6f), FVector(0.6f, W, 1.2f), BadgeColor);

    // Header: coloured letter badge, name, tag
    const float BadgeSize = 11.f;
    const float NameSize = 4.f;
    const float TagSize = 3.f;
    const bool bBadge = !Site.Letter.IsEmpty();
    float TextLeft = LeftY;
    if (bBadge)
    {
        const float BadgeZ = Top - Margin - BadgeSize * 0.5f;
        DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(0.2f, LeftY - BadgeSize * 0.5f, BadgeZ), FVector(0.6f, BadgeSize, BadgeSize), BadgeColor);
        DiveUI::MakeText(this, Root, Site.Letter, FVector(FrontX + 0.4f, LeftY - BadgeSize * 0.5f, BadgeZ + 4.2f), 8.f, FColor(10, 20, 30));
        TextLeft = LeftY - BadgeSize - 2.5f;
    }
    DiveUI::MakeText(this, Root, Site.Name, FVector(FrontX, TextLeft, Top - Margin), NameSize, TitleColor, EHTA_Left);
    DiveUI::MakeText(this, Root, Kid ? FString(Kid->Tag) : Site.Tagline, FVector(FrontX, TextLeft, Top - Margin - NameSize - 1.2f), TagSize, TaglineColor, EHTA_Left);

    // DIVE button along the bottom
    const float ButtonHeight = 13.f;
    const float ButtonZ = Centre.Z - H * 0.5f + Margin + ButtonHeight * 0.5f;
    // Sites are bought with points (the editor, with no save loaded, shows everything open)
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const int32 NeedPoints = UProgressionSubsystem::GetSiteUnlockPoints(Site.Letter);
    const bool bLocked = Progress && !Progress->IsSiteUnlocked(Site.Letter);
    const bool bCanBuy = bLocked && Progress->CanBuySite(Site.Letter);
    FString Label = TEXT("DIVE!");
    float LabelSize = 6.f;
    FLinearColor Base(0.02f, 0.22f, 0.08f), Fill(0.04f, 0.40f, 0.14f), Accent(0.15f, 0.90f, 0.35f);
    if (bLocked)
    {
        LabelSize = 3.8f;
        if (bCanBuy)
        {
            Label = FString::Printf(TEXT("Unlock for %s points"), *FText::AsNumber(NeedPoints).ToString());
            Base = FLinearColor(0.26f, 0.15f, 0.0f); Fill = FLinearColor(0.44f, 0.26f, 0.0f); Accent = FLinearColor(1.0f, 0.72f, 0.05f);
        }
        else
        {
            Label = FString::Printf(TEXT("Locked: needs %s points"), *FText::AsNumber(NeedPoints).ToString());
            Base = Fill = FLinearColor(0.05f, 0.055f, 0.07f); Accent = FLinearColor(0.25f, 0.27f, 0.30f);
        }
    }
    UHandTouchPad* Pad = DiveUI::MakeAccentButton(this, Root, CubeMesh, ColorMaterial, FVector(3.f, Centre.Y, ButtonZ),
                                                  W - 2.f * Margin, ButtonHeight, Label, LabelSize, HoldSeconds, Base, Fill, Accent);
    Pad->PadIndex = bLocked ? 100 + Index : Index;      // 100+ = unlock this site
    Pad->Extent.Z = ButtonHeight * 0.5f + 1.5f;         // easy to hit
    if (bLocked && !bCanBuy) Pad->bEnabled = false;
    Pad->OnPressed.AddDynamic(this, &ADiveSiteBoard::HandlePadPressed);

    // Picture on the left; blurb and the Depth / Skill meters to its right
    const float ContentTop = Top - Margin - BadgeSize - 2.f;
    const float ContentBottom = ButtonZ + ButtonHeight * 0.5f + 2.f;
    const float PicSize = FMath::Max(5.f, FMath::Min(ContentTop - ContentBottom, W * 0.42f));
    if (Site.Picture)
    {
        DiveUI::MakePicture(this, Root, PlaneMesh, PictureMaterial, PictureParameter, Site.Picture,
                            FVector(FrontX, LeftY - PicSize * 0.5f, ContentBottom + PicSize * 0.5f), PicSize, PicSize, PictureRotation);
    }
    const float RightLeftY = Site.Picture ? LeftY - PicSize - 2.5f : LeftY;
    const float RightWidth = RightLeftY - (Centre.Y - W * 0.5f + Margin);
    const float BlurbSize = 2.8f;
    const int32 Chars = FMath::Max(10, FMath::FloorToInt(RightWidth / (BlurbSize * 0.56f)));
    const FString Blurb = Kid ? FString(Kid->Blurb) : Site.Description;
    DiveUI::MakeText(this, Root, DiveUI::Wrap(Blurb, Chars), FVector(FrontX, RightLeftY, ContentBottom + PicSize), BlurbSize, BodyColor, EHTA_Left);

    if (Kid)
    {
        const float RowPitch = 5.6f;
        const float BlockTop = ContentBottom + 2.f * RowPitch;
        const struct { const TCHAR* Name; const TCHAR* Word; int32 Level; } Rows[2] = {
            { TEXT("Depth"), DepthWords[FMath::Clamp(Kid->Depth, 1, 3) - 1], Kid->Depth },
            { TEXT("Skill"), SkillWords[FMath::Clamp(Kid->Skill, 1, 3) - 1], Kid->Skill },
        };
        for (int32 r = 0; r < 2; ++r)
        {
            const float RowTop = BlockTop - r * RowPitch;
            DiveUI::MakeText(this, Root, FString::Printf(TEXT("%s: %s"), Rows[r].Name, Rows[r].Word), FVector(FrontX, RightLeftY, RowTop), 2.7f, TaglineColor, EHTA_Left);
            DiveUI::MakeMeter(this, Root, CubeMesh, ColorMaterial, 0.2f, RightLeftY, RowTop - 2.7f - 1.2f, FMath::Min(RightWidth, 26.f), 1.2f,
                              Rows[r].Level / 3.f, LevelColor(Rows[r].Level), TrackColor);
        }
    }
}

void ADiveSiteBoard::HandlePadPressed(UHandTouchPad* Pad)
{
    if (!Pad) return;
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);

    // Unlock pad: spend the points, then redraw the board (not inside the pad's own event, it is about to be rebuilt)
    if (Pad->PadIndex >= 100)
    {
        const int32 Index = Pad->PadIndex - 100;
        if (Progress && Sites.IsValidIndex(Index) && Progress->BuySite(Sites[Index].Letter))
        {
            if (UWorld* World = GetWorld())
            {
                World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { Rebuild(); }));
            }
        }
        return;
    }

    // Belt and braces: a locked site's button is disabled, but check here as well
    if (Sites.IsValidIndex(Pad->PadIndex))
    {
        if (Progress && !Progress->IsSiteUnlocked(Sites[Pad->PadIndex].Letter)) return;
    }
    DiveTo(Pad->PadIndex);
}

bool ADiveSiteBoard::DiveTo(int32 SiteIndex)
{
    if (!Sites.IsValidIndex(SiteIndex) || Sites[SiteIndex].Level.IsNull())
    {
        UE_LOG(LogDiveSiteBoard, Warning, TEXT("DiveTo(%d): no such site, or it has no level"), SiteIndex);
        return false;
    }
    if (!UDiveTravelLibrary::TravelToLevel(this, Sites[SiteIndex].Level)) return false;

    // One trip at a time: switch the other buttons off
    TInlineComponentArray<UHandTouchPad*> Pads(this);
    for (UHandTouchPad* P : Pads)
    {
        if (P && P->PadIndex != SiteIndex) P->bEnabled = false;
    }
    UE_LOG(LogDiveSiteBoard, Log, TEXT("Diving at %s %s"), *Sites[SiteIndex].Letter, *Sites[SiteIndex].Name);
    return true;
}

int32 ADiveSiteBoard::FindSiteIndex(const FString& LetterOrName) const
{
    for (int32 i = 0; i < Sites.Num(); ++i)
    {
        if (Sites[i].Letter.Equals(LetterOrName, ESearchCase::IgnoreCase) ||
            Sites[i].Name.Equals(LetterOrName, ESearchCase::IgnoreCase))
        {
            return i;
        }
    }
    return INDEX_NONE;
}

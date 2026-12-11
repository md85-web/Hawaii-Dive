#include "DiveSiteBoard.h"
#include "DiveTravel.h"
#include "DiveUIBuild.h"
#include "HandTouchPad.h"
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
    const FLinearColor PanelColor(0.01f, 0.025f, 0.05f);
    const FLinearColor FrameColor(0.03f, 0.03f, 0.035f);
    const FLinearColor ButtonColor(0.0f, 0.10f, 0.14f);
    const FLinearColor ButtonFill(0.0f, 0.55f, 0.75f);
    const FColor TitleColor(140, 230, 255);
    const FColor TaglineColor(255, 225, 150);
    const FColor BodyColor(235, 240, 245);
    constexpr float FrontX = 0.6f;     // text and pictures sit just in front of the panel face (X = 0)
    constexpr float Gap = 4.f;
    constexpr float Margin = 2.f;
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
    const float InstrSize = 3.f;
    const float TitleSize = 6.5f;
    const float InstrTop = MapTop + 1.5f + InstrSize;
    const float TitleTop = InstrTop + 1.5f + TitleSize;
    const float HeaderTop = TitleTop + Margin;

    if (OverviewPicture)
    {
        DiveUI::MakePicture(this, Root, PlaneMesh, PictureMaterial, PictureParameter, OverviewPicture,
                            FVector(FrontX, 0.f, MapBottom + MapHeight * 0.5f), MapWidth, MapHeight, PictureRotation);
    }
    DiveUI::MakeText(this, Root, Instructions, FVector(FrontX, 0.f, InstrTop), InstrSize, TaglineColor);
    DiveUI::MakeText(this, Root, Title, FVector(FrontX, 0.f, TitleTop), TitleSize, TitleColor);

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

    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-1.f, Centre.Y, Centre.Z), FVector(2.f, W, H), PanelColor);

    // Name across the top, tagline under it
    const float NameSize = 4.2f;
    const float TaglineSize = 2.6f;
    const FString Name = Site.Letter.IsEmpty() ? Site.Name : FString::Printf(TEXT("%s   %s"), *Site.Letter, *Site.Name);
    DiveUI::MakeText(this, Root, Name, FVector(FrontX, Centre.Y, Top - Margin), NameSize, TitleColor);
    DiveUI::MakeText(this, Root, Site.Tagline, FVector(FrontX, Centre.Y, Top - Margin - NameSize - 1.f), TaglineSize, TaglineColor);

    // DIVE button along the bottom
    const float ButtonHeight = 11.f;
    const float ButtonZ = Centre.Z - H * 0.5f + Margin + ButtonHeight * 0.5f;
    const FString Label = Site.Letter.IsEmpty() ? FString(TEXT("DIVE")) : FString::Printf(TEXT("DIVE  %s"), *Site.Letter);
    UHandTouchPad* Pad = DiveUI::MakeButton(this, Root, CubeMesh, ColorMaterial, FVector(3.f, Centre.Y, ButtonZ),
                                            W - 2.f * Margin, ButtonHeight, Label, TEXT("Diving in..."), 4.f, HoldSeconds,
                                            ButtonColor, ButtonFill);
    Pad->PadIndex = Index;
    Pad->OnPressed.AddDynamic(this, &ADiveSiteBoard::HandlePadPressed);

    // Picture on the left, description to its right, between the tagline and the button
    const float ContentTop = Top - Margin - NameSize - 1.f - TaglineSize - 2.5f;
    const float ContentBottom = ButtonZ + ButtonHeight * 0.5f + 2.f;
    const float PicSize = FMath::Max(5.f, FMath::Min(ContentTop - ContentBottom, W * 0.45f));
    if (Site.Picture)
    {
        DiveUI::MakePicture(this, Root, PlaneMesh, PictureMaterial, PictureParameter, Site.Picture,
                            FVector(FrontX, LeftY - PicSize * 0.5f, ContentTop - PicSize * 0.5f), PicSize, PicSize, PictureRotation);
    }
    const float TextLeftY = Site.Picture ? LeftY - PicSize - 2.5f : LeftY;
    DiveUI::MakeText(this, Root, DiveUI::Wrap(Site.Description, WrapChars), FVector(FrontX, TextLeftY, ContentTop),
                     DescriptionTextSize, BodyColor, EHTA_Left);
}

void ADiveSiteBoard::HandlePadPressed(UHandTouchPad* Pad)
{
    if (Pad) DiveTo(Pad->PadIndex);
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

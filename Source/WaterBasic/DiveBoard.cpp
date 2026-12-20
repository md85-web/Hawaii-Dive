#include "DiveBoard.h"
#include "DiveSubsystem.h"
#include "SafariSubsystem.h"
#include "ProgressionSubsystem.h"
#include "PhotoJournalSubsystem.h"
#include "FishSpeciesData.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

// Layout, in cm, on the board's face. The board faces +X; a diver looking at it has +Y on their LEFT,
// so the text column sits at +Y and the photo grid at -Y.
namespace DiveBoardLayout
{
    constexpr float Width = 220.f;
    constexpr float Height = 150.f;
    constexpr float FrontX = 1.f;                 // just in front of the backing
    constexpr float TextLeftY = 100.f;            // left edge of the text column (diver's left)
    constexpr float PhotosLeftY = -5.f;           // left edge of the photo grid
    constexpr float TopZ = 52.f;                  // first line under the title
    constexpr float Gap = 4.f;
}

ADiveBoard::ADiveBoard()
{
    PrimaryActorTick.bCanEverTick = false;      // event-driven

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneAsset(TEXT("/Engine/BasicShapes/Plane.Plane"));
    if (PlaneAsset.Succeeded()) PlaneMesh = PlaneAsset.Object;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    // 220 x 150 cm panel, 2 cm thick, just behind the text
    Backing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Backing"));
    Backing->SetupAttachment(Root);
    Backing->SetRelativeLocation(FVector(-1.5f, 0.f, 0.f));
    Backing->SetRelativeScale3D(FVector(0.02f, DiveBoardLayout::Width / 100.f, DiveBoardLayout::Height / 100.f));
    Backing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Backing->SetGenerateOverlapEvents(false);
    if (CubeAsset.Succeeded()) Backing->SetStaticMesh(CubeAsset.Object);

    auto MakeText = [this](const TCHAR* Name, const FVector& Location, EHorizTextAligment HAlign, float Size, const FColor& Color)
    {
        UTextRenderComponent* T = CreateDefaultSubobject<UTextRenderComponent>(Name);
        T->SetupAttachment(Root);
        T->SetRelativeLocation(Location);
        T->SetHorizontalAlignment(HAlign);
        T->SetVerticalAlignment(EVRTA_TextTop);
        T->SetWorldSize(Size);
        T->SetTextRenderColor(Color);
        T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        T->SetGenerateOverlapEvents(false);
        return T;
    };
    using namespace DiveBoardLayout;
    TitleText  = MakeText(TEXT("TitleText"),  FVector(FrontX, 0.f, Height * 0.5f - 5.f), EHTA_Center, 9.f, FColor(140, 230, 255));
    StatusText = MakeText(TEXT("StatusText"), FVector(FrontX, TextLeftY, TopZ), EHTA_Left, 4.5f, FColor::White);
    GuideText  = MakeText(TEXT("GuideText"),  FVector(FrontX, TextLeftY, -8.f), EHTA_Left, 4.5f, FColor(200, 255, 200));
    TitleText->SetText(FText::FromString(TEXT("DIVE LOG")));
}

void ADiveBoard::BeginPlay()
{
    Super::BeginPlay();

    StatusText->SetWorldSize(TextSize);
    GuideText->SetWorldSize(TextSize);

    UWorld* World = GetWorld();
    if (UDiveSubsystem* Dive = World ? World->GetSubsystem<UDiveSubsystem>() : nullptr)
    {
        if (bOverrideDiveTiming)
        {
            Dive->SurfaceToEndSeconds = SurfaceToEndSeconds;
            Dive->MinDiveSeconds = MinDiveSeconds;
        }
        Dive->OnDiveEnded.AddDynamic(this, &ADiveBoard::HandleDiveEnded);
        Dive->OnDiveStateChanged.AddDynamic(this, &ADiveBoard::HandleDiveStateChanged);
    }
    if (USafariSubsystem* Safari = World ? World->GetSubsystem<USafariSubsystem>() : nullptr)
    {
        Safari->OnGoalsChanged.AddDynamic(this, &ADiveBoard::HandleGoalsChanged);
    }
    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this))
    {
        Journal = J;
        J->OnPhotoRecorded.AddDynamic(this, &ADiveBoard::HandlePhotoRecorded);
    }
    Refresh();
}

void ADiveBoard::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(DeferredRefresh);
        if (UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>())
        {
            Dive->OnDiveEnded.RemoveDynamic(this, &ADiveBoard::HandleDiveEnded);
            Dive->OnDiveStateChanged.RemoveDynamic(this, &ADiveBoard::HandleDiveStateChanged);
        }
        if (USafariSubsystem* Safari = World->GetSubsystem<USafariSubsystem>())
        {
            Safari->OnGoalsChanged.RemoveDynamic(this, &ADiveBoard::HandleGoalsChanged);
        }
    }
    // The journal outlives the level: always unbind from it
    if (UPhotoJournalSubsystem* J = Journal.Get())
    {
        J->OnPhotoRecorded.RemoveDynamic(this, &ADiveBoard::HandlePhotoRecorded);
    }
    Super::EndPlay(EndPlayReason);
}

void ADiveBoard::HandleDiveEnded(const FDiveSummary& Summary)  { Refresh(); }
void ADiveBoard::HandleDiveStateChanged(EDiveState NewState)   { Refresh(); }
void ADiveBoard::HandleGoalsChanged()                          { Refresh(); }

void ADiveBoard::HandlePhotoRecorded(const FPhotoResult& Result)
{
    // The camera saves a new best photo AFTER this event (in its shutter handler), so redraw next frame,
    // once the new image is on disk
    if (UWorld* World = GetWorld())
    {
        DeferredRefresh = World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &ADiveBoard::Refresh));
    }
}

FString ADiveBoard::BuildStatusText() const
{
    const UWorld* World = GetWorld();
    const UDiveSubsystem* Dive = World ? World->GetSubsystem<UDiveSubsystem>() : nullptr;
    UPhotoJournalSubsystem* J = Journal.Get();
    if (!Dive) return FString();

    FString Out;
    switch (Dive->GetState())
    {
    case EDiveState::Diving:
        Out = FString::Printf(TEXT("Dive %d in progress\nScore %d   Photos %d\n"),
                              Dive->GetDiveNumber(), Dive->GetDiveScore(), Dive->GetDivePhotos());
        break;
    case EDiveState::Surfacing:
        Out = FString::Printf(TEXT("Dive %d surfacing...\nScore %d   Photos %d\n"),
                              Dive->GetDiveNumber(), Dive->GetDiveScore(), Dive->GetDivePhotos());
        break;
    case EDiveState::Ready:
    default:
        if (!Dive->HasLastDive())
        {
            Out = TEXT("Swim down to start your first dive\n\n");
        }
        else
        {
            const FDiveSummary Last = Dive->GetLastDive();
            const int32 Secs = FMath::FloorToInt(Last.DurationSeconds);
            Out = FString::Printf(TEXT("Last dive (%d)\nScore %d   Photos %d\nTime %02d:%02d   Max %.1f m\n"),
                                  Last.DiveNumber, Last.Score, Last.Photos, Secs / 60, Secs % 60, Last.MaxDepthCm / 100.f);
            if (Last.BestShotSpecies)
            {
                Out += FString::Printf(TEXT("Best shot: %s +%d\n"), *Last.BestShotSpecies->GetLabel(), Last.BestShotPoints);
            }
            if (Last.NewSpecies.Num() > 0)
            {
                TArray<FString> Names;
                for (const TObjectPtr<UFishSpeciesData>& S : Last.NewSpecies) if (S) Names.Add(S->GetLabel());
                Out += FString::Printf(TEXT("New: %s\n"), *FString::Join(Names, TEXT(", ")));
            }
            Out += TEXT("Swim down to dive again\n");
        }
        break;
    }

    if (const USafariSubsystem* Safari = World->GetSubsystem<USafariSubsystem>())
    {
        if (Safari->GetGoals().Num() > 0)
        {
            Out += FString::Printf(TEXT("\nPHOTO SAFARI  %d / %d\n%s\n"),
                                   Safari->GetCompletedCount(), Safari->GetGoals().Num(), *Safari->BuildGoalsText());
        }
    }

    if (J)
    {
        const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
        Out += FString::Printf(TEXT("Lifetime %d pts   %d photos   %d goals"), J->GetTotalScore(), J->GetPhotosTaken(), J->GetGoalsCompleted());
        if (Shop) Out += FString::Printf(TEXT("\nTo spend %d pts   (menu button: Upgrades)"), Shop->GetBalance());
    }
    return Out;
}

void ADiveBoard::EnsureThumbnails(int32 Count)
{
    using namespace DiveBoardLayout;
    const float W = ThumbnailWidth;
    const float H = ThumbnailWidth * 9.f / 16.f;
    const float LabelH = TextSize * 0.7f + 2.f;
    const int32 Columns = FMath::Max(1, ThumbnailColumns);

    while (Thumbnails.Num() < Count)
    {
        const int32 i = Thumbnails.Num();
        const int32 Col = i % Columns;
        const int32 Row = i / Columns;

        // Grid running to the diver's right (-Y) and down (-Z)
        const float CenterY = PhotosLeftY - W * 0.5f - Col * (W + Gap);
        const float CenterZ = TopZ - H * 0.5f - Row * (H + LabelH + Gap);

        UStaticMeshComponent* Plane = NewObject<UStaticMeshComponent>(this);
        Plane->SetupAttachment(Root);
        Plane->SetStaticMesh(PlaneMesh);
        Plane->SetRelativeLocation(FVector(FrontX, CenterY, CenterZ));
        Plane->SetRelativeRotation(ThumbnailRotation);
        // After the -90 pitch, the plane's X runs vertically and Y horizontally (the engine plane is 100 x 100)
        Plane->SetRelativeScale3D(FVector(H / 100.f, W / 100.f, 1.f));
        Plane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Plane->SetGenerateOverlapEvents(false);
        Plane->SetCastShadow(false);
        Plane->RegisterComponent();

        UMaterialInstanceDynamic* MID = nullptr;
        if (PhotoMaterial)
        {
            MID = UMaterialInstanceDynamic::Create(PhotoMaterial, this);
            Plane->SetMaterial(0, MID);
        }

        UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this);
        Label->SetupAttachment(Root);
        Label->SetRelativeLocation(FVector(FrontX, CenterY, CenterZ - H * 0.5f - 1.f));
        Label->SetHorizontalAlignment(EHTA_Center);
        Label->SetVerticalAlignment(EVRTA_TextTop);
        Label->SetWorldSize(TextSize * 0.7f);
        Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Label->RegisterComponent();

        Thumbnails.Add(Plane);
        ThumbnailMaterials.Add(MID);
        ThumbnailLabels.Add(Label);
    }
}

void ADiveBoard::Refresh()
{
    StatusText->SetText(FText::FromString(BuildStatusText()));

    UPhotoJournalSubsystem* J = Journal.Get();
    if (!J)
    {
        GuideText->SetText(FText::FromString(TEXT("No photo journal")));
        return;
    }

    // ---- Field guide list ----
    const TArray<FFieldGuideEntry> Guide = J->GetFieldGuide();
    int32 Found = 0;
    for (const FFieldGuideEntry& E : Guide) Found += E.bDiscovered ? 1 : 0;

    const UEnum* RarityEnum = StaticEnum<EFishRarity>();
    FString List = FString::Printf(TEXT("FIELD GUIDE   %d / %d\n"), Found, Guide.Num());
    for (const FFieldGuideEntry& E : Guide)
    {
        if (!E.Species) continue;
        const FString Rarity = RarityEnum ? RarityEnum->GetNameStringByValue(static_cast<int64>(E.Species->Rarity)) : FString();
        List += E.bDiscovered
            ? FString::Printf(TEXT("[x] %s   best %d\n"), *E.Species->GetFullLabel(), E.BestScore)
            : FString::Printf(TEXT("[  ] ???   (%s)\n"), *Rarity);
    }
    GuideText->SetText(FText::FromString(List));

    // ---- Best photos ----
    const int32 Slots = FMath::Min(Guide.Num(), MaxThumbnails);
    EnsureThumbnails(Slots);
    for (int32 i = 0; i < Thumbnails.Num(); ++i)
    {
        UStaticMeshComponent* Plane = Thumbnails[i];
        UTextRenderComponent* Label = ThumbnailLabels[i];
        UMaterialInstanceDynamic* MID = ThumbnailMaterials[i];
        if (!Plane || !Label) continue;

        if (i >= Slots)
        {
            Plane->SetHiddenInGame(true);
            Label->SetHiddenInGame(true);
            continue;
        }

        const FFieldGuideEntry& E = Guide[i];
        UTexture2D* Photo = (E.bDiscovered && E.Species) ? J->LoadBestPhoto(E.Species) : nullptr;
        if (Photo && MID)
        {
            MID->SetTextureParameterValue(PhotoTextureParameter, Photo);
            Plane->SetHiddenInGame(false);
        }
        else
        {
            Plane->SetHiddenInGame(true);     // undiscovered, or no photo saved yet
        }

        Label->SetHiddenInGame(false);
        Label->SetText(FText::FromString(E.bDiscovered && E.Species ? E.Species->GetFullLabel() : FString(TEXT("???"))));
    }
}

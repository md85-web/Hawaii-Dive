#include "DiveMenu.h"
#include "DiveTravel.h"
#include "DiveUIBuild.h"
#include "HandTouchPad.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    // Button order, top to bottom; stored in each pad's PadIndex
    enum EMenuButton : int32 { MenuResume = 0, MenuHub = 1, MenuExit = 2 };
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
}

void ADiveMenu::BeginPlay()
{
    Super::BeginPlay();

    const bool bInHub = UDiveTravelLibrary::IsInHub(this);

    // Layout, top to bottom, centred on the actor
    constexpr float Margin = 2.5f;
    constexpr float TitleSize = 5.f;
    constexpr float HintSize = 2.2f;
    constexpr float ButtonHeight = 9.f;
    constexpr float ButtonGap = 3.f;
    constexpr int32 NumButtons = 3;
    const float Height = Margin + TitleSize + 1.f + HintSize + 3.f + NumButtons * ButtonHeight + (NumButtons - 1) * ButtonGap + Margin;
    const float Top = Height * 0.5f;
    const float ButtonWidth = Width - 2.f * Margin;

    DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(-1.f, 0.f, 0.f), FVector(2.f, Width, Height),
                    FLinearColor(0.01f, 0.025f, 0.05f));
    DiveUI::MakeText(this, Root, TEXT("MENU"), FVector(0.6f, 0.f, Top - Margin), TitleSize, FColor(140, 230, 255));
    DiveUI::MakeText(this, Root, TEXT("Hold a hand on a button"), FVector(0.6f, 0.f, Top - Margin - TitleSize - 1.f),
                     HintSize, FColor(255, 225, 150));

    struct FButtonDef { const TCHAR* Label; const TCHAR* Hold; float Seconds; FLinearColor Base; FLinearColor Fill; };
    const FButtonDef Defs[NumButtons] = {
        { TEXT("Resume"),        TEXT("Resume"),        ResumeHoldSeconds, FLinearColor(0.f, 0.10f, 0.14f), FLinearColor(0.f, 0.55f, 0.75f) },
        { TEXT("Return to Hub"), TEXT("To the hub..."), HubHoldSeconds,    FLinearColor(0.f, 0.10f, 0.14f), FLinearColor(0.f, 0.55f, 0.75f) },
        { TEXT("Exit Game"),     TEXT("Exiting..."),    ExitHoldSeconds,   FLinearColor(0.14f, 0.02f, 0.02f), FLinearColor(0.8f, 0.15f, 0.1f) },
    };

    float Z = Top - Margin - TitleSize - 1.f - HintSize - 3.f - ButtonHeight * 0.5f;
    for (int32 i = 0; i < NumButtons; ++i, Z -= ButtonHeight + ButtonGap)
    {
        if (i == MenuHub && bInHub)
        {
            // Already there: a greyed-out note instead of the button
            DiveUI::MakeBox(this, Root, CubeMesh, ColorMaterial, FVector(1.5f, 0.f, Z), FVector(3.f, ButtonWidth, ButtonHeight),
                            FLinearColor(0.03f, 0.03f, 0.03f));
            DiveUI::MakeText(this, Root, TEXT("You are at the hub"), FVector(3.5f, 0.f, Z + 1.75f), 3.5f, FColor(130, 130, 130));
            continue;
        }
        UHandTouchPad* Pad = DiveUI::MakeButton(this, Root, CubeMesh, ColorMaterial, FVector(3.f, 0.f, Z), ButtonWidth, ButtonHeight,
                                                Defs[i].Label, Defs[i].Hold, 3.5f, Defs[i].Seconds, Defs[i].Base, Defs[i].Fill);
        Pad->PadIndex = i;
        // Stacked buttons: keep each touch box to its own button so one hand can't fill two
        Pad->Extent.Z = ButtonHeight * 0.5f + ButtonGap * 0.5f;
        Pad->OnPressed.AddDynamic(this, &ADiveMenu::HandlePadPressed);
    }
}

void ADiveMenu::HandlePadPressed(UHandTouchPad* Pad)
{
    if (!Pad) return;
    switch (Pad->PadIndex)
    {
    case MenuResume:
        Close();
        break;
    case MenuHub:
        UDiveTravelLibrary::ReturnToHub(this);
        break;
    case MenuExit:
        UDiveTravelLibrary::QuitGame(this);
        break;
    default:
        break;
    }
}

void ADiveMenu::Close()
{
    Destroy();
}

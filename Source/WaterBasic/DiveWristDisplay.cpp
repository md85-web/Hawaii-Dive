#include "DiveWristDisplay.h"
#include "DiveSubsystem.h"
#include "PhotoJournalSubsystem.h"
#include "PhotoCameraComponent.h"
#include "PhotoCamera.h"
#include "VRSwimPawn.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Components/TextRenderComponent.h"

UDiveWristDisplay::UDiveWristDisplay()
{
    PrimaryComponentTick.bCanEverTick = false;     // timer-driven
}

void UDiveWristDisplay::SetDisplay(const FString& InText, const FColor& Color)
{
    if (!Text) return;
    Text->SetText(FText::FromString(InText));
    Text->SetTextRenderColor(Color);
}

void UDiveWristDisplay::BeginPlay()
{
    Super::BeginPlay();

    // The text itself, under this component (so moving this component in the Blueprint moves the text)
    Text = NewObject<UTextRenderComponent>(GetOwner());
    Text->SetupAttachment(this);
    Text->SetHorizontalAlignment(EHTA_Center);
    Text->SetVerticalAlignment(EVRTA_TextCenter);
    Text->SetWorldSize(TextSize);
    Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Text->SetGenerateOverlapEvents(false);
    Text->SetCastShadow(false);
    Text->SetText(FText::GetEmpty());
    Text->RegisterComponent();

    if (UWorld* World = GetWorld())
    {
        if (UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>())
        {
            Dive->OnDiveEnded.AddDynamic(this, &UDiveWristDisplay::HandleDiveEnded);
            Dive->OnDiveStateChanged.AddDynamic(this, &UDiveWristDisplay::HandleDiveStateChanged);
        }
        World->GetTimerManager().SetTimer(RefreshTimer, FTimerDelegate::CreateUObject(this, &UDiveWristDisplay::Refresh),
                                          1.f / FMath::Max(0.5f, RefreshHz), /*bLoop=*/true);
    }
    Refresh();
}

void UDiveWristDisplay::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(RefreshTimer);
        if (UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>())
        {
            Dive->OnDiveEnded.RemoveDynamic(this, &UDiveWristDisplay::HandleDiveEnded);
            Dive->OnDiveStateChanged.RemoveDynamic(this, &UDiveWristDisplay::HandleDiveStateChanged);
        }
    }
    if (Text)
    {
        Text->DestroyComponent();
        Text = nullptr;
    }
    Super::EndPlay(EndPlayReason);
}

void UDiveWristDisplay::ToggleShown()
{
    bShown = !bShown;
    if (Text) Text->SetHiddenInGame(!bShown);
    if (bShown) Refresh();
}

void UDiveWristDisplay::HandleDiveEnded(const FDiveSummary& Summary)
{
    const UWorld* World = GetWorld();
    SummaryUntil = World ? World->GetTimeSeconds() + SummarySeconds : 0.0;
    Refresh();
}

void UDiveWristDisplay::HandleDiveStateChanged(EDiveState NewState)
{
    if (NewState == EDiveState::Diving) SummaryUntil = 0.0;   // diving again hides the old summary
    Refresh();
}

UPhotoCameraComponent* UDiveWristDisplay::FindLens() const
{
    const AVRSwimPawn* Pawn = Cast<AVRSwimPawn>(GetOwner());
    return (Pawn && Pawn->PhotoCamera) ? Pawn->PhotoCamera->Lens.Get() : nullptr;
}

void UDiveWristDisplay::Refresh()
{
    if (!bShown) return;
    const UWorld* World = GetWorld();
    const UDiveSubsystem* Dive = World ? World->GetSubsystem<UDiveSubsystem>() : nullptr;
    UPhotoJournalSubsystem* Journal = UPhotoJournalSubsystem::Get(this);
    if (!Dive) return;

    const FString Species = Journal
        ? FString::Printf(TEXT("Species %d / %d"), Journal->GetDiscoveredCount(), Journal->GetSpeciesTotal())
        : FString();

    const UPhotoCameraComponent* Lens = FindLens();
    const int32 Film = Lens ? Lens->GetFilmRemaining() : -1;
    const FString FilmText = Film >= 0 ? FString::Printf(TEXT("Film %d"), Film) : FString(TEXT("Film --"));

    const int32 Secs = FMath::FloorToInt(Dive->GetDiveSeconds());
    const FString Clock = FString::Printf(TEXT("%02d:%02d"), Secs / 60, Secs % 60);

    FString Out;
    FColor Color(140, 230, 255);
    switch (Dive->GetState())
    {
    case EDiveState::Diving:
        Out = FString::Printf(TEXT("DIVE %d   %s\nDepth %.1f m\n%s   Score %d\n%s"),
                               Dive->GetDiveNumber(), *Clock, Dive->GetDepthCm() / 100.f,
                               *FilmText, Dive->GetDiveScore(), *Species);
        break;

    case EDiveState::Surfacing:
        Out = FString::Printf(TEXT("SURFACING\nDive ends in %d\nSwim down to keep going\nScore %d"),
                               FMath::CeilToInt(Dive->GetSurfaceCountdown()), Dive->GetDiveScore());
        Color = FColor(255, 210, 120);
        break;

    case EDiveState::Ready:
    default:
        if (Dive->HasLastDive() && World && World->GetTimeSeconds() < SummaryUntil)
        {
            const FDiveSummary Last = Dive->GetLastDive();
            const int32 LastSecs = FMath::FloorToInt(Last.DurationSeconds);
            Out = FString::Printf(TEXT("DIVE %d COMPLETE\n%d pts   %d photos\n%02d:%02d   max %.1f m\n%s"),
                                   Last.DiveNumber, Last.Score, Last.Photos, LastSecs / 60, LastSecs % 60,
                                   Last.MaxDepthCm / 100.f,
                                   Last.NewSpecies.Num() > 0
                                       ? *FString::Printf(TEXT("%d NEW SPECIES!"), Last.NewSpecies.Num())
                                       : *Species);
            Color = FColor(140, 255, 160);
        }
        else
        {
            Out = FString::Printf(TEXT("Swim down to start dive %d\n%s\nTotal %d pts"),
                                   Dive->GetDiveNumber() + 1, *Species, Journal ? Journal->GetTotalScore() : 0);
        }
        break;
    }

    SetDisplay(Out, Color);
}

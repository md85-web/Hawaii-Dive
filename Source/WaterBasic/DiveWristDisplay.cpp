#include "DiveWristDisplay.h"
#include "DiveSubsystem.h"
#include "SafariSubsystem.h"
#include "BreathSubsystem.h"
#include "FishRegistrySubsystem.h"
#include "SwimMovementComponent.h"
#include "ProgressionSubsystem.h"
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
    Text->SetWorldSize(FMath::Max(TextSize, 2.0f));   // big enough to read on the wrist, whatever an old Blueprint value says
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
        ? FString::Printf(TEXT("Fish found %d / %d"), Journal->GetDiscoveredCount(), Journal->GetSpeciesTotal())
        : FString();

    const UPhotoCameraComponent* Lens = FindLens();
    const int32 Film = Lens ? Lens->GetFilmRemaining() : -1;
    const FString FilmText = Film >= 0 ? FString::Printf(TEXT("Photos left %d"), Film) : FString(TEXT("Photos left --"));

    const int32 Secs = FMath::FloorToInt(Dive->GetDiveSeconds());
    const FString Clock = FString::Printf(TEXT("%d:%02d"), Secs / 60, Secs % 60);

    FString Out;
    FColor Color(160, 240, 255);
    switch (Dive->GetState())
    {
    case EDiveState::Diving:
    {
        // Three short lines: points and time, photos left, fish found
        Out = FString::Printf(TEXT("%d points   %s\n%s\n%s"), Dive->GetDiveScore(), *Clock, *FilmText, *Species);
        const UBreathSubsystem* Breath = World->GetSubsystem<UBreathSubsystem>();
        if (Breath && Breath->IsLow())
        {
            Out = TEXT("Low air! Swim up!\n") + Out;
            Color = FColor(255, 150, 120);
        }
        else if (Breath && Breath->GetHealth() < Breath->GetMaxHealth() - 0.5f && Breath->GetHealth() < 35.f)
        {
            Out = TEXT("Take it easy! Rest.\n") + Out;
            Color = FColor(255, 150, 120);
        }
        if (const UFishRegistrySubsystem* Registry = World->GetSubsystem<UFishRegistrySubsystem>())
        {
            if (Registry->HasRecentThreat())
            {
                Out = FString::Printf(TEXT("Careful! %s is near\n"), *Registry->GetThreatName()) + Out;
                Color = FColor(255, 170, 100);
            }
        }
        break;
    }

    case EDiveState::Surfacing:
        Out = FString::Printf(TEXT("Going up!\nDive ends in %d\nSwim down to stay"), FMath::CeilToInt(Dive->GetSurfaceCountdown()));
        Color = FColor(255, 215, 130);
        break;

    case EDiveState::Ready:
    default:
        if (Dive->HasLastDive() && World && World->GetTimeSeconds() < SummaryUntil)
        {
            const FDiveSummary Last = Dive->GetLastDive();
            Out = FString::Printf(TEXT("Great dive!\n%d points   %d photos\n%s"),
                                   Last.Score, Last.Photos,
                                   Last.NewSpecies.Num() > 0
                                       ? *FString::Printf(TEXT("%d new fish!"), Last.NewSpecies.Num())
                                       : *Species);
            Color = FColor(150, 255, 170);
        }
        else
        {
            const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
            Out = FString::Printf(TEXT("Swim down to dive!\n%d points to spend"), Shop ? Shop->GetBalance() : 0);
            if (Shop) Out += FString::Printf(TEXT("\nRank: %s"), *Shop->GetRankTitle().ToString());
            if (Shop)
            {
                for (int32 u = 0; u < static_cast<int32>(EUpgrade::Count); ++u)
                {
                    if (Shop->CanBuy(static_cast<EUpgrade>(u))) { Out += TEXT("\nYou can buy an upgrade!"); break; }
                }
            }
        }
        break;
    }

    // Photo goals while a dive is on (the first lines only), and a banner for a goal just finished
    if (const USafariSubsystem* Safari = World ? World->GetSubsystem<USafariSubsystem>() : nullptr)
    {
        const FString Recent = Safari->GetRecentCompletionText();
        if (!Recent.IsEmpty())
        {
            Out = FString::Printf(TEXT("Goal done!\n%s\n\n%s"), *Recent, *Out);
            Color = FColor(150, 255, 170);
        }
        else if (Dive->GetState() != EDiveState::Ready && Safari->GetGoals().Num() > 0)
        {
            TArray<FString> GoalLines;
            Safari->BuildGoalsText().ParseIntoArray(GoalLines, TEXT("\n"), true);
            for (int32 g = 0; g < GoalLines.Num() && g < 3; ++g)
            {
                Out += (g == 0 ? TEXT("\n\n") : TEXT("\n")) + GoalLines[g];
            }
        }
    }

    SetDisplay(Out, Color);
}

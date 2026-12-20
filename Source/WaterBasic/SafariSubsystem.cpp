#include "SafariSubsystem.h"
#include "FishBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogSafari, Log, All);

bool USafariSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId USafariSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(USafariSubsystem, STATGROUP_Tickables);
}

void USafariSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);

    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(&InWorld))
    {
        Journal = J;
        J->OnPhotoRecorded.AddDynamic(this, &USafariSubsystem::HandlePhotoRecorded);
    }
    if (UDiveSubsystem* D = InWorld.GetSubsystem<UDiveSubsystem>())
    {
        Dive = D;
        LastState = D->GetState();
        D->OnDiveStateChanged.AddDynamic(this, &USafariSubsystem::HandleDiveStateChanged);
    }
}

void USafariSubsystem::Deinitialize()
{
    if (UPhotoJournalSubsystem* J = Journal.Get()) J->OnPhotoRecorded.RemoveDynamic(this, &USafariSubsystem::HandlePhotoRecorded);
    if (UDiveSubsystem* D = Dive.Get()) D->OnDiveStateChanged.RemoveDynamic(this, &USafariSubsystem::HandleDiveStateChanged);
    Super::Deinitialize();
}

int32 USafariSubsystem::RewardFor(ESafariTier Tier) const
{
    switch (Tier)
    {
    case ESafariTier::Easy:   return EasyReward;
    case ESafariTier::Medium: return MediumReward;
    default:                  return HardReward;
    }
}

FSafariGoal USafariSubsystem::MakeGoal(ESafariGoalType Type, ESafariTier Tier, UFishSpeciesData* Species, int32 Target) const
{
    FSafariGoal G;
    G.Type = Type;
    G.Tier = Tier;
    G.Species = Species;
    G.Target = Target;
    G.Reward = RewardFor(Tier);
    return G;
}

void USafariSubsystem::CollectLevelSpecies(TArray<UFishSpeciesData*>& Out) const
{
    Out.Reset();
    const UWorld* World = GetWorld();
    if (!World) return;
    for (TActorIterator<AFishBase> It(World); It; ++It)
    {
        if (UFishSpeciesData* S = It->GetSpecies()) Out.AddUnique(S);
    }
}

void USafariSubsystem::RollGoals()
{
    Goals.Reset();
    DiveSpecies.Reset();

    TArray<UFishSpeciesData*> Here;
    CollectLevelSpecies(Here);
    const UPhotoJournalSubsystem* J = Journal.Get();

    // Easy: one named species that is common here, else any species here, else "2 different species"
    TArray<UFishSpeciesData*> Common, Uncommon, Undiscovered;
    for (UFishSpeciesData* S : Here)
    {
        (S->Rarity == EFishRarity::Common ? Common : Uncommon).Add(S);
        if (J && !J->IsDiscovered(S)) Undiscovered.Add(S);
    }
    UFishSpeciesData* EasySpecies = nullptr;
    if (Common.Num() > 0) EasySpecies = Common[FMath::RandRange(0, Common.Num() - 1)];
    else if (Here.Num() > 0) EasySpecies = Here[FMath::RandRange(0, Here.Num() - 1)];

    ESafariGoalType EasyType = ESafariGoalType::DistinctSpecies;
    if (EasySpecies)
    {
        Goals.Add(MakeGoal(ESafariGoalType::PhotographSpecies, ESafariTier::Easy, EasySpecies, 1));
        EasyType = ESafariGoalType::PhotographSpecies;
    }
    else
    {
        Goals.Add(MakeGoal(ESafariGoalType::DistinctSpecies, ESafariTier::Easy, nullptr, 2));
    }

    // Medium
    TArray<FSafariGoal> Medium;
    Medium.Add(MakeGoal(ESafariGoalType::UnstartledShot, ESafariTier::Medium, nullptr, 1));
    if (Here.Num() >= 3) Medium.Add(MakeGoal(ESafariGoalType::DistinctSpecies, ESafariTier::Medium, nullptr, 3));
    if (Uncommon.Num() > 0) Medium.Add(MakeGoal(ESafariGoalType::UncommonOrRarer, ESafariTier::Medium, nullptr, 1));
    Goals.Add(Medium[FMath::RandRange(0, Medium.Num() - 1)]);

    // Hard
    TArray<FSafariGoal> Hard;
    Hard.Add(MakeGoal(ESafariGoalType::ReachDepth, ESafariTier::Hard, nullptr, FMath::RoundToInt(DepthGoalCm)));
    Hard.Add(MakeGoal(ESafariGoalType::FishInFrame, ESafariTier::Hard, nullptr, 5));
    if (Undiscovered.Num() > 0) Hard.Add(MakeGoal(ESafariGoalType::NewSpecies, ESafariTier::Hard, nullptr, 1));
    Goals.Add(Hard[FMath::RandRange(0, Hard.Num() - 1)]);

    (void)EasyType;
    UE_LOG(LogSafari, Log, TEXT("Rolled %d goals from %d species here"), Goals.Num(), Here.Num());
    OnGoalsChanged.Broadcast();
}

void USafariSubsystem::HandleDiveStateChanged(EDiveState NewState)
{
    if (LastState == EDiveState::Ready && NewState == EDiveState::Diving) RollGoals();
    LastState = NewState;
}

void USafariSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    const UDiveSubsystem* D = Dive.Get();
    if (!D || D->GetState() == EDiveState::Ready) return;

    for (FSafariGoal& G : Goals)
    {
        if (G.bComplete || G.Type != ESafariGoalType::ReachDepth) continue;
        const int32 Depth = FMath::RoundToInt(D->GetMaxDepthCm());
        if (Depth != G.Progress)
        {
            G.Progress = Depth;
            if (G.Progress >= G.Target) Complete(G);
        }
    }
}

void USafariSubsystem::HandlePhotoRecorded(const FPhotoResult& Result)
{
    const UDiveSubsystem* D = Dive.Get();
    if (!D || D->GetState() == EDiveState::Ready || !Result.Species) return;

    DiveSpecies.AddUnique(Result.Species);

    bool bChanged = false;
    for (FSafariGoal& G : Goals)
    {
        if (G.bComplete) continue;
        const int32 Before = G.Progress;
        switch (G.Type)
        {
        case ESafariGoalType::PhotographSpecies:
            if (Result.Species == G.Species) G.Progress = 1;
            break;
        case ESafariGoalType::DistinctSpecies:
            G.Progress = DiveSpecies.Num();
            break;
        case ESafariGoalType::NewSpecies:
            if (Result.bNewSpecies) G.Progress = 1;
            break;
        case ESafariGoalType::UncommonOrRarer:
            if (Result.Species->Rarity != EFishRarity::Common) G.Progress = 1;
            break;
        case ESafariGoalType::UnstartledShot:
            if (Result.Calm > 1.01f) G.Progress = 1;
            break;
        case ESafariGoalType::FishInFrame:
            G.Progress = FMath::Max(G.Progress, Result.FishInFrame);
            break;
        default: break;
        }
        if (G.Progress != Before)
        {
            bChanged = true;
            if (G.Progress >= G.Target) Complete(G);
        }
    }
    if (bChanged) OnGoalsChanged.Broadcast();
}

void USafariSubsystem::Complete(FSafariGoal& Goal)
{
    if (Goal.bComplete) return;
    Goal.bComplete = true;
    Goal.Progress = FMath::Max(Goal.Progress, Goal.Target);

    const FString Text = FormatGoal(Goal);
    if (UPhotoJournalSubsystem* J = Journal.Get())
    {
        J->AddBonus(Goal.Reward, Text);
        J->NoteGoalCompleted();
    }
    if (const UWorld* World = GetWorld())
    {
        RecentTime = World->GetTimeSeconds();
    }
    RecentText = Text;
    UE_LOG(LogSafari, Log, TEXT("Goal complete: %s"), *Text);
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 6.f, FColor::Green, FString::Printf(TEXT("GOAL COMPLETE  %s"), *Text));
    OnGoalCompleted.Broadcast(Goal);
    OnGoalsChanged.Broadcast();
}

void USafariSubsystem::ForceComplete(int32 Index)
{
    if (Goals.IsValidIndex(Index)) { Complete(Goals[Index]); }
}

int32 USafariSubsystem::GetCompletedCount() const
{
    int32 N = 0;
    for (const FSafariGoal& G : Goals) N += G.bComplete ? 1 : 0;
    return N;
}

FString USafariSubsystem::FormatGoal(const FSafariGoal& G) const
{
    FString What;
    switch (G.Type)
    {
    case ESafariGoalType::PhotographSpecies:
        What = FString::Printf(TEXT("Photograph %s"), G.Species ? *G.Species->GetFullLabel() : TEXT("a fish"));
        break;
    case ESafariGoalType::DistinctSpecies:
        What = FString::Printf(TEXT("Photograph %d different species"), G.Target);
        break;
    case ESafariGoalType::NewSpecies:
        What = TEXT("Photograph a new species");
        break;
    case ESafariGoalType::UncommonOrRarer:
        What = TEXT("Photograph an uncommon fish");
        break;
    case ESafariGoalType::UnstartledShot:
        What = TEXT("Photograph a calm fish");
        break;
    case ESafariGoalType::FishInFrame:
        What = FString::Printf(TEXT("Get %d fish in one photo"), G.Target);
        break;
    case ESafariGoalType::ReachDepth:
        What = FString::Printf(TEXT("Dive below %.0f m"), G.Target / 100.f);
        break;
    }

    if (G.bComplete) return FString::Printf(TEXT("[x] %s  +%d"), *What, G.Reward);

    if (G.Target > 1 && G.Type != ESafariGoalType::ReachDepth)
        return FString::Printf(TEXT("[ ] %s  %d/%d"), *What, FMath::Min(G.Progress, G.Target), G.Target);
    if (G.Type == ESafariGoalType::ReachDepth)
        return FString::Printf(TEXT("[ ] %s  %.1f m"), *What, G.Progress / 100.f);
    return FString::Printf(TEXT("[ ] %s  +%d"), *What, G.Reward);
}

FString USafariSubsystem::BuildGoalsText() const
{
    FString Out;
    for (const FSafariGoal& G : Goals)
    {
        if (!Out.IsEmpty()) Out += TEXT("\n");
        Out += FormatGoal(G);
    }
    return Out;
}

FString USafariSubsystem::GetRecentCompletionText(float WithinSeconds) const
{
    const UWorld* World = GetWorld();
    if (!World || RecentText.IsEmpty()) return FString();
    return (World->GetTimeSeconds() - RecentTime) <= WithinSeconds ? RecentText : FString();
}

void USafariSubsystem::LogStatus() const
{
    FString Out = FString::Printf(TEXT("Safari: %d / %d goals done\n%s"), GetCompletedCount(), Goals.Num(), *BuildGoalsText());
    UE_LOG(LogSafari, Log, TEXT("%s"), *Out);
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Out);
}

// ---- Console: Safari.Status, Safari.Roll, Safari.Complete <index> ----
namespace
{
    USafariSubsystem* FindSafari(UWorld* Given)
    {
        if (Given && (Given->WorldType == EWorldType::PIE || Given->WorldType == EWorldType::Game))
        {
            if (USafariSubsystem* S = Given->GetSubsystem<USafariSubsystem>()) return S;
        }
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* W = Context.World();
                if (W && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game))
                {
                    if (USafariSubsystem* S = W->GetSubsystem<USafariSubsystem>()) return S;
                }
            }
        }
        UE_LOG(LogSafari, Warning, TEXT("No safari: run it while playing."));
        return nullptr;
    }
}

static FAutoConsoleCommandWithWorld GSafariStatusCommand(
    TEXT("Safari.Status"), TEXT("Shows this dive's Photo Safari goals and progress"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (const USafariSubsystem* S = FindSafari(World)) S->LogStatus();
    }));

static FAutoConsoleCommandWithWorld GSafariRollCommand(
    TEXT("Safari.Roll"), TEXT("Picks a fresh set of Photo Safari goals now"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (USafariSubsystem* S = FindSafari(World)) { S->RollGoals(); S->LogStatus(); }
    }));

static FAutoConsoleCommandWithWorldAndArgs GSafariCompleteCommand(
    TEXT("Safari.Complete"), TEXT("Safari.Complete <index>: finishes goal 0, 1 or 2 now"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (USafariSubsystem* S = FindSafari(World)) S->ForceComplete(Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0);
    }));

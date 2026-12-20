#include "PhotoJournalSubsystem.h"
#include "PhotoJournalSaveGame.h"
#include "FishSpeciesData.h"
#include "FishBase.h"
#include "HAL/PlatformTime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/Paths.h"
#include "Algo/Sort.h"

DEFINE_LOG_CATEGORY_STATIC(LogPhotoJournal, Log, All);

const FString UPhotoJournalSubsystem::SlotName = TEXT("PhotoJournal");

// ------------------------------------------------------------------ Lifetime

void UPhotoJournalSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    LoadJournal();
}

void UPhotoJournalSubsystem::Deinitialize()
{
    SaveJournal(/*bAsync=*/false);     // the game is closing: write it now, not in the background
    Super::Deinitialize();
}

UPhotoJournalSubsystem* UPhotoJournalSubsystem::Get(const UObject* WorldContext)
{
    const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
    const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
    return GI ? GI->GetSubsystem<UPhotoJournalSubsystem>() : nullptr;
}

// ------------------------------------------------------------------ Saving

UPhotoJournalSaveGame* UPhotoJournalSubsystem::MakeSaveObject() const
{
    UPhotoJournalSaveGame* Save = Cast<UPhotoJournalSaveGame>(
        UGameplayStatics::CreateSaveGameObject(UPhotoJournalSaveGame::StaticClass()));
    if (!Save) return nullptr;

    Save->TotalScore = TotalScore;
    Save->PhotosTaken = PhotosTaken;
    Save->GoalsCompleted = GoalsCompleted;
    Records.GenerateValueArray(Save->SpeciesRecords);
    Save->RecentPhotos = RecentPhotos;
    return Save;
}

void UPhotoJournalSubsystem::SaveJournal(bool bAsync)
{
    UPhotoJournalSaveGame* Save = MakeSaveObject();
    if (!Save) return;

    if (bAsync)
    {
        // Serialises now, writes the file on another thread: no hitch in the headset
        UGameplayStatics::AsyncSaveGameToSlot(Save, SlotName, 0);
    }
    else if (!UGameplayStatics::SaveGameToSlot(Save, SlotName, 0))
    {
        UE_LOG(LogPhotoJournal, Warning, TEXT("Could not save the photo journal"));
    }
}

void UPhotoJournalSubsystem::LoadJournal()
{
    Records.Reset();
    RecentPhotos.Reset();
    TotalScore = DiveScore = PhotosTaken = GoalsCompleted = 0;

    if (!UGameplayStatics::DoesSaveGameExist(SlotName, 0))
    {
        UE_LOG(LogPhotoJournal, Log, TEXT("No photo journal saved yet; starting a new one"));
        return;
    }

    const UPhotoJournalSaveGame* Save = Cast<UPhotoJournalSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
    if (!Save)
    {
        UE_LOG(LogPhotoJournal, Warning, TEXT("Photo journal save could not be read; starting a new one"));
        return;
    }

    TotalScore = Save->TotalScore;
    PhotosTaken = Save->PhotosTaken;
    GoalsCompleted = Save->GoalsCompleted;
    for (const FPhotoJournalSpeciesRecord& Record : Save->SpeciesRecords)
    {
        if (Record.Species.IsValid()) Records.Add(Record.Species, Record);
    }
    RecentPhotos = Save->RecentPhotos;

    UE_LOG(LogPhotoJournal, Log, TEXT("Loaded photo journal: %d points, %d photos, %d species"),
           TotalScore, PhotosTaken, Records.Num());
}

FString UPhotoJournalSubsystem::GetPhotoDirectory() const
{
    return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PhotoJournal"));
}

// ------------------------------------------------------------------ Recording

void UPhotoJournalSubsystem::RecordPhoto(FPhotoResult& Result)
{
    if (!Result.bHasSubject || !Result.Species) return;

    const FSoftObjectPath Key(Result.Species.Get());
    const bool bNew = !Records.Contains(Key);

    FPhotoJournalSpeciesRecord& Record = Records.FindOrAdd(Key);
    if (bNew)
    {
        Record.Species = Key;
        Record.FirstPhotographed = FDateTime::Now();
    }
    Result.bNewBest = bNew || Result.Points > Record.BestScore;
    Record.BestScore = FMath::Max(Record.BestScore, Result.Points);
    ++Record.PhotoCount;

    TotalScore += Result.Points;
    DiveScore += Result.Points;
    ++PhotosTaken;

    FPhotoJournalEntry& Entry = RecentPhotos.AddDefaulted_GetRef();
    Entry.Species = Key;
    Entry.Points = Result.Points;
    Entry.bNewSpecies = Result.bNewSpecies;
    Entry.Centering = Result.Centering;
    Entry.Framing = Result.Framing;
    Entry.Calm = Result.Calm;
    Entry.When = FDateTime::Now();
    if (RecentPhotos.Num() > MaxRecentPhotos)
    {
        RecentPhotos.RemoveAt(0, RecentPhotos.Num() - MaxRecentPhotos);
    }

    UE_LOG(LogPhotoJournal, Log, TEXT("Photo of %s: +%d%s%s (dive %d, total %d, %d species found)"),
           *Result.Species->GetLabel(), Result.Points,
           Result.bNewSpecies ? TEXT(" NEW SPECIES") : TEXT(""), (!bNew && Result.bNewBest) ? TEXT(" new best") : TEXT(""),
           DiveScore, TotalScore, Records.Num());

    SaveJournal(/*bAsync=*/true);

    OnPhotoRecorded.Broadcast(Result);
    if (bNew) OnSpeciesDiscovered.Broadcast(Result.Species.Get());
}

void UPhotoJournalSubsystem::AddBonus(int32 Points, const FString& Reason)
{
    if (Points <= 0) return;
    TotalScore += Points;
    DiveScore += Points;
    UE_LOG(LogPhotoJournal, Log, TEXT("Bonus +%d (%s): dive %d, total %d"), Points, *Reason, DiveScore, TotalScore);
    SaveJournal(/*bAsync=*/true);
}

void UPhotoJournalSubsystem::NoteGoalCompleted()
{
    ++GoalsCompleted;
    SaveJournal(/*bAsync=*/true);
}

void UPhotoJournalSubsystem::SaveBestPhoto(const UFishSpeciesData* Species, UTextureRenderTarget2D* Image)
{
    if (!Species || !Image) return;

    const FSoftObjectPath Key(Species);
    FPhotoJournalSpeciesRecord* Record = Records.Find(Key);
    if (!Record) return;    // RecordPhoto always runs first

    // One file per species, overwritten by each new best: Saved/PhotoJournal/DA_Fish_Manini.png
    const FString Dir = GetPhotoDirectory();
    const FString FileName = Species->GetName() + TEXT(".png");
    IFileManager::Get().MakeDirectory(*Dir, /*Tree=*/true);

    // An 8-bit render target exports as PNG. This reads the pixels back from the GPU (a brief stall).
    UKismetRenderingLibrary::ExportRenderTarget(GetGameInstance(), Image, Dir, FileName);

    Record->BestPhotoFile = FPaths::Combine(Dir, FileName);
    PhotoCache.Remove(Key);       // the old texture is out of date
    SaveJournal(/*bAsync=*/true);

    UE_LOG(LogPhotoJournal, Log, TEXT("Saved best photo of %s to %s"), *Species->GetLabel(), *Record->BestPhotoFile);
}

// ------------------------------------------------------------------ Queries

const FPhotoJournalSpeciesRecord* UPhotoJournalSubsystem::FindRecord(const UFishSpeciesData* Species) const
{
    return Species ? Records.Find(FSoftObjectPath(Species)) : nullptr;
}

bool UPhotoJournalSubsystem::IsDiscovered(const UFishSpeciesData* Species) const
{
    return FindRecord(Species) != nullptr;
}

int32 UPhotoJournalSubsystem::GetBestScore(const UFishSpeciesData* Species) const
{
    const FPhotoJournalSpeciesRecord* Record = FindRecord(Species);
    return Record ? Record->BestScore : 0;
}

int32 UPhotoJournalSubsystem::GetPhotoCount(const UFishSpeciesData* Species) const
{
    const FPhotoJournalSpeciesRecord* Record = FindRecord(Species);
    return Record ? Record->PhotoCount : 0;
}

// ------------------------------------------------------------------ Field guide

void UPhotoJournalSubsystem::CacheAllSpecies()
{
    if (bSpeciesCached) return;
    bSpeciesCached = true;
    AllSpecies.Reset();

    // Every FishSpeciesData asset the project has. Redirectors left behind by moved assets are a
    // different class, so they don't show up twice.
    // Packaged builds only contain cooked assets: if a species is only ever set on a spawner in a level
    // that isn't cooked, add its folder to Project Settings > Packaging > Additional Asset Directories to Cook.
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    TArray<FAssetData> Assets;
    Registry.GetAssetsByClass(UFishSpeciesData::StaticClass()->GetClassPathName(), Assets, /*bSearchSubClasses=*/true);

    TArray<UFishSpeciesData*> Found;
    for (const FAssetData& Asset : Assets)
    {
        if (UFishSpeciesData* Species = Cast<UFishSpeciesData>(Asset.GetAsset()))
        {
            Found.Add(Species);
        }
    }

    // Common first, rare last, then by name: the order a diver tends to find them
    Algo::Sort(Found, [](const UFishSpeciesData* A, const UFishSpeciesData* B)
    {
        if (A->Rarity != B->Rarity) return static_cast<uint8>(A->Rarity) < static_cast<uint8>(B->Rarity);
        return A->GetLabel() < B->GetLabel();
    });
    for (UFishSpeciesData* Species : Found) AllSpecies.Add(Species);
}

int32 UPhotoJournalSubsystem::GetSpeciesTotal()
{
    CacheAllSpecies();
    return AllSpecies.Num();
}

TArray<FFieldGuideEntry> UPhotoJournalSubsystem::GetFieldGuide()
{
    CacheAllSpecies();

    TArray<FFieldGuideEntry> Guide;
    Guide.Reserve(AllSpecies.Num());
    for (UFishSpeciesData* Species : AllSpecies)
    {
        FFieldGuideEntry& Entry = Guide.AddDefaulted_GetRef();
        Entry.Species = Species;
        if (const FPhotoJournalSpeciesRecord* Record = FindRecord(Species))
        {
            Entry.bDiscovered = true;
            Entry.BestScore = Record->BestScore;
            Entry.PhotoCount = Record->PhotoCount;
            Entry.FirstPhotographed = Record->FirstPhotographed;
            Entry.BestPhotoFile = Record->BestPhotoFile;
        }
    }
    return Guide;
}

UTexture2D* UPhotoJournalSubsystem::LoadBestPhoto(const UFishSpeciesData* Species)
{
    const FPhotoJournalSpeciesRecord* Record = FindRecord(Species);
    if (!Record || Record->BestPhotoFile.IsEmpty()) return nullptr;

    if (const TObjectPtr<UTexture2D>* Cached = PhotoCache.Find(Record->Species))
    {
        return Cached->Get();
    }
    if (!FPaths::FileExists(Record->BestPhotoFile)) return nullptr;

    UTexture2D* Texture = UKismetRenderingLibrary::ImportFileAsTexture2D(GetGameInstance(), Record->BestPhotoFile);
    if (Texture) PhotoCache.Add(Record->Species, Texture);
    return Texture;
}

// ------------------------------------------------------------------ Resetting

void UPhotoJournalSubsystem::ResetDive()
{
    DiveScore = 0;
}

void UPhotoJournalSubsystem::ResetJournal()
{
    Records.Reset();
    RecentPhotos.Reset();
    PhotoCache.Reset();
    TotalScore = DiveScore = PhotosTaken = GoalsCompleted = 0;

    UGameplayStatics::DeleteGameInSlot(SlotName, 0);
    IFileManager::Get().DeleteDirectory(*GetPhotoDirectory(), /*RequireExists=*/false, /*Tree=*/true);
    UE_LOG(LogPhotoJournal, Log, TEXT("Photo journal wiped"));
}

// ------------------------------------------------------------------ Console output

void UPhotoJournalSubsystem::LogScore() const
{
    const FString Line = FString::Printf(TEXT("Photo.Score: dive %d | total %d | %d photos | %d species found"),
                                         DiveScore, TotalScore, PhotosTaken, Records.Num());
    UE_LOG(LogPhotoJournal, Log, TEXT("%s"), *Line);
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Line);
}

void UPhotoJournalSubsystem::LogFieldGuide()
{
    const TArray<FFieldGuideEntry> Guide = GetFieldGuide();
    int32 Found = 0;
    for (const FFieldGuideEntry& E : Guide) Found += E.bDiscovered ? 1 : 0;

    TArray<FString> Lines;
    Lines.Add(FString::Printf(TEXT("---- Field guide: %d / %d found ----"), Found, Guide.Num()));
    const UEnum* RarityEnum = StaticEnum<EFishRarity>();
    for (const FFieldGuideEntry& E : Guide)
    {
        const FString Rarity = RarityEnum ? RarityEnum->GetNameStringByValue(static_cast<int64>(E.Species->Rarity)) : TEXT("");
        Lines.Add(E.bDiscovered
            ? FString::Printf(TEXT("  [x] %s (%s): best %d, %d photos%s"), *E.Species->GetLabel(), *Rarity,
                              E.BestScore, E.PhotoCount, E.BestPhotoFile.IsEmpty() ? TEXT("") : TEXT(", photo saved"))
            : FString::Printf(TEXT("  [ ] ??? (%s)"), *Rarity));      // undiscovered species stay a mystery
    }

    for (const FString& L : Lines) UE_LOG(LogPhotoJournal, Log, TEXT("%s"), *L);
    if (GEngine)
    {
        for (int32 i = Lines.Num() - 1; i >= 0; --i) GEngine->AddOnScreenDebugMessage(-1, 10.f, FColor::Cyan, Lines[i]);
    }
}

// ------------------------------------------------------------------ Console commands

namespace
{
    // The journal lives on the game instance of the running game (PIE or standalone)
    UPhotoJournalSubsystem* FindJournal(UWorld* Given)
    {
        if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(Given)) return J;
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                if (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
                {
                    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(Context.World())) return J;
                }
            }
        }
        UE_LOG(LogPhotoJournal, Warning, TEXT("No photo journal: run it while playing (PIE)."));
        return nullptr;
    }
}

static FAutoConsoleCommandWithWorld GPhotoScoreCommand(
    TEXT("Photo.Score"), TEXT("Dive score, lifetime score, photo count, species found"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (const UPhotoJournalSubsystem* J = FindJournal(World)) J->LogScore();
    }));

static FAutoConsoleCommandWithWorld GPhotoGuideCommand(
    TEXT("Photo.Guide"), TEXT("Lists the field guide: every species, found or not, with best score"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (UPhotoJournalSubsystem* J = FindJournal(World)) J->LogFieldGuide();
    }));

static FAutoConsoleCommandWithWorld GPhotoNewDiveCommand(
    TEXT("Photo.NewDive"), TEXT("Starts a new dive: the dive score goes back to 0"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (UPhotoJournalSubsystem* J = FindJournal(World)) { J->ResetDive(); J->LogScore(); }
    }));

static FAutoConsoleCommandWithWorld GPhotoResetCommand(
    TEXT("Photo.Reset"), TEXT("Wipes the photo journal: scores, discoveries, saved photos and the save file"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (UPhotoJournalSubsystem* J = FindJournal(World)) { J->ResetJournal(); J->LogScore(); }
    }));


// ---- Repeat photos ----

float UPhotoJournalSubsystem::GetRepeatMultiplier(const AFishBase* Fish) const
{
    if (!Fish || !Fish->GetSpecies()) return 1.f;
    const double Now = FPlatformTime::Seconds();
    float F = 0.f;
    if (const FFatigue* Fat = SpeciesFatigue.Find(Fish->GetSpecies()))
    {
        F = FMath::Max(0.f, Fat->Value - static_cast<float>((Now - Fat->Time) / FMath::Max(1.f, RepeatRecoverySeconds)));
    }
    float M = F <= FreePhotos ? 1.f : FMath::Max(MinRepeatMultiplier, 1.f / (1.f + RepeatFalloff * (F - FreePhotos)));
    if (const double* Last = FishLastPhoto.Find(Fish))
    {
        if (Now - *Last < SameFishSeconds) M = FMath::Max(MinRepeatMultiplier, M * 0.5f);
    }
    return M;
}

void UPhotoJournalSubsystem::NoteRepeat(const AFishBase* Fish, float FatigueGain)
{
    if (!Fish || !Fish->GetSpecies()) return;
    const double Now = FPlatformTime::Seconds();
    FFatigue& Fat = SpeciesFatigue.FindOrAdd(Fish->GetSpecies());
    const float Current = FMath::Max(0.f, Fat.Value - static_cast<float>((Now - Fat.Time) / FMath::Max(1.f, RepeatRecoverySeconds)));
    Fat.Value = Current + FatigueGain;
    Fat.Time = Now;
    FishLastPhoto.Add(Fish, Now);
    if (FishLastPhoto.Num() > 256)
    {
        for (auto It = FishLastPhoto.CreateIterator(); It; ++It)
            if (!It.Key().IsValid() || Now - It.Value() > SameFishSeconds) It.RemoveCurrent();
    }
}

float UPhotoJournalSubsystem::GetSceneryRepeatMultiplier(const FVector& Where) const
{
    const double Now = FPlatformTime::Seconds();
    int32 Recent = 0;
    for (const TPair<FVector, double>& S : SceneryShots)
        if (Now - S.Value < 300.0 && FVector::DistSquared(S.Key, Where) < FMath::Square(2000.f)) ++Recent;
    return Recent == 0 ? 1.f : FMath::Max(0.2f, 1.f / (1.f + 0.7f * Recent));
}

void UPhotoJournalSubsystem::NoteScenery(const FVector& Where)
{
    const double Now = FPlatformTime::Seconds();
    SceneryShots.RemoveAll([Now](const TPair<FVector, double>& S) { return Now - S.Value > 300.0; });
    SceneryShots.Emplace(Where, Now);
}

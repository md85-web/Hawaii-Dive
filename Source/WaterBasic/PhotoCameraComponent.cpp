#include "PhotoCameraComponent.h"
#include "DiveWatch.h"
#include "VRSwimPawn.h"
#include "ProgressionSubsystem.h"
#include "PhotoCameraSettings.h"
#include "PhotoJournalSubsystem.h"
#include "FishBase.h"
#include "FishSpeciesData.h"
#include "FishRegistrySubsystem.h"
#include "FishSteeringComponent.h"
#include "SwimDebug.h"
#include "ZoneSubsystem.h"
#include "CaveContent.h"
#include "EngineUtils.h"
#include "Misc/ConfigCacheIni.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogPhotoCamera, Log, All);

namespace
{
    // Middle of the fish's mesh. The actor origin can sit at the nose or tail depending on the mesh.
    FVector GetFishCenter(const AFishBase* Fish)
    {
        return (Fish->Mesh && Fish->Mesh->IsRegistered()) ? Fish->Mesh->Bounds.Origin : Fish->GetActorLocation();
    }

    float GetFishRadius(const AFishBase* Fish)
    {
        return Fish->Mesh ? FMath::Max(1.f, Fish->Mesh->Bounds.SphereRadius) : 20.f;
    }
}

UPhotoCameraComponent::UPhotoCameraComponent()
{
    // Event-driven: nothing to do per frame unless the result text is up or the debug cone is on
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

const UPhotoCameraSettings* UPhotoCameraComponent::GetSettings() const
{
    return Settings ? Settings.Get() : GetDefault<UPhotoCameraSettings>();
}

void UPhotoCameraComponent::SetSettings(UPhotoCameraSettings* InSettings)
{
    Settings = InSettings;
}

void UPhotoCameraComponent::BeginPlay()
{
    Super::BeginPlay();

    ReloadFilm();

    // Floating result text. Made at runtime so the camera actor doesn't need another component.
    // Real 3D text, so it shows in the headset (screen messages don't).
    FeedbackText = NewObject<UTextRenderComponent>(GetOwner());
    FeedbackText->SetupAttachment(this);
    FeedbackText->SetRelativeLocation(FeedbackOffset);
    FeedbackText->SetHorizontalAlignment(EHTA_Center);
    FeedbackText->SetVerticalAlignment(EVRTA_TextBottom);
    FeedbackText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FeedbackText->SetUsingAbsoluteRotation(true);   // we aim it at the player ourselves
    FeedbackText->SetUsingAbsoluteScale(true);      // same readable size whatever the parent's scale
    FeedbackText->SetWorldSize(FeedbackTextSize);
    FeedbackText->SetText(FText::GetEmpty());
    FeedbackText->SetHiddenInGame(true);
    FeedbackText->RegisterComponent();

    // Follow Swim.Debug on/off without asking every frame
    DebugChangedHandle = SwimDebug::OnChanged().AddUObject(this, &UPhotoCameraComponent::RefreshTickState);
    RefreshTickState();
}

void UPhotoCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    SwimDebug::OnChanged().Remove(DebugChangedHandle);
    StopHaptic();
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HapticTimer);
    }
    if (FeedbackText)
    {
        FeedbackText->DestroyComponent();
        FeedbackText = nullptr;
    }
    Super::EndPlay(EndPlayReason);
}

void UPhotoCameraComponent::RefreshTickState()
{
    SetComponentTickEnabled(bFeedbackVisible || (bShowDebugCone && SwimDebug::IsEnabled()));
}

void UPhotoCameraComponent::SetShowDebugCone(bool bShow)
{
    bShowDebugCone = bShow;
    RefreshTickState();
}

bool UPhotoCameraComponent::IsReady() const
{
    const UWorld* World = GetWorld();
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const float CooldownMul = Progress ? Progress->GetCameraCooldownMultiplier() : 1.f;
    return World && World->GetTimeSeconds() - LastPhotoTime >= GetSettings()->Cooldown * CooldownMul;
}

int32 UPhotoCameraComponent::GetFilmRemaining() const
{
    return GetSettings()->FilmCount > 0 ? FilmRemaining : -1;   // -1 = unlimited
}

void UPhotoCameraComponent::ReloadFilm()
{
    FilmRemaining = GetSettings()->FilmCount;
    if (FilmRemaining > 0)
    {
        if (const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this)) FilmRemaining += Progress->GetExtraFilm();
    }
}

FPhotoResult UPhotoCameraComponent::TakePhoto()
{
    return TakePhotoFrom(GetComponentLocation(), GetForwardVector());
}

FPhotoResult UPhotoCameraComponent::TakePhotoFrom(const FVector& ViewLocation, const FVector& ViewDirection)
{
    return TakePhotoFromWithFov(ViewLocation, ViewDirection, GetSettings()->FieldOfViewDeg);
}

FPhotoResult UPhotoCameraComponent::TakePhotoFromWithFov(const FVector& ViewLocation, const FVector& ViewDirection, float FovDeg)
{
    ShotFovDeg = FMath::Clamp(FovDeg, 1.f, 170.f);
    FPhotoResult Result;
    UWorld* World = GetWorld();
    const FVector Dir = ViewDirection.GetSafeNormal();
    if (!World || Dir.IsNearlyZero()) return Result;

    if (!IsReady())
    {
        Result.bTooSoon = true;
        return Result;
    }
    LastPhotoTime = World->GetTimeSeconds();
    const UPhotoCameraSettings* S = GetSettings();

    // ---- Film: an empty camera clicks, buzzes softly and takes nothing ----
    if (S->FilmCount > 0)
    {
        if (FilmRemaining <= 0)
        {
            Result.bOutOfFilm = true;
            Result.FilmRemaining = 0;
            UE_LOG(LogPhotoCamera, Log, TEXT("Snap: out of film"));
            if (S->EmptySound) UGameplayStatics::PlaySoundAtLocation(this, S->EmptySound, ViewLocation);
            ShowFeedback(Result);
            OnShutter.Broadcast(Result);
            return Result;
        }
        --FilmRemaining;       // every shot uses film, even an empty frame, like a real camera
    }
    Result.FilmRemaining = GetFilmRemaining();

    if (S->ShutterSound) UGameplayStatics::PlaySoundAtLocation(this, S->ShutterSound, ViewLocation);

    UFishRegistrySubsystem* Registry = World->GetSubsystem<UFishRegistrySubsystem>();
    // The journal (EX 17) lives on the game instance: discoveries are remembered across dives and sessions
    UPhotoJournalSubsystem* Journal = UPhotoJournalSubsystem::Get(this);
    if (!Registry)
    {
        UE_LOG(LogPhotoCamera, Warning, TEXT("No fish registry in this world; restart the editor after building."));
    }

    const UProgressionSubsystem* RangeProgress = UProgressionSubsystem::Get(this);
    const float RangeMul = RangeProgress ? RangeProgress->GetCameraRangeMultiplier() : 1.f;

    // 1. Everything in range (a sphere), then 2. only what is inside the cone.
    //    Comparing cosines avoids an acos per fish: inside when cos(angle) >= cos(half FOV).
    TArray<AFishBase*> Nearby;
    if (Registry) Registry->GetFishNear(ViewLocation, S->MaxRange * RangeMul, Nearby);

    const float CosHalfFov = FMath::Cos(FMath::DegreesToRadians(ShotFovDeg * 0.5f));

    struct FCandidate
    {
        AFishBase* Fish = nullptr;
        float Points = 0.f;      // discovery bonus included, so a new species wins a tie-break
        float Base = 0.f;        // the same without the discovery bonus (multipliers apply to this)
        float Centering = 0.f;
        float Framing = 0.f;
        float Calm = 1.f;
        float Repeat = 1.f;      // < 1 when this species / fish was photographed a lot lately (already in Points and Base)
        bool bNew = false;
    };
    TArray<FCandidate> Candidates;

    for (AFishBase* Fish : Nearby)
    {
        if (!Fish || !Fish->GetSpecies()) continue;

        const FVector ToFish = GetFishCenter(Fish) - ViewLocation;
        const float Dist = ToFish.Size();
        if (Dist < 1.f || Dist > S->MaxRange * RangeMul) continue;
        if (FVector::DotProduct(ToFish / Dist, Dir) < CosHalfFov) continue;

        FCandidate& C = Candidates.AddDefaulted_GetRef();
        C.Fish = Fish;
        C.Points = ScoreFish(Fish, ViewLocation, Dir, C.Centering, C.Framing, C.Calm);
        C.Repeat = Journal ? Journal->GetRepeatMultiplier(Fish) : 1.f;
        C.Points *= C.Repeat;
        C.Base = C.Points;
        C.bNew = Journal && !Journal->IsDiscovered(Fish->GetSpecies());
        if (C.bNew) C.Points += DiscoveryBonus;
    }
    Result.FishInFrame = Candidates.Num();

    // 3. Best first; the first one the lens can actually see is the subject. Up to MaxChecks visible fish are
    //    counted for the group bonus, so a crowded frame costs at most that many line traces.
    Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Points > B.Points; });
    constexpr int32 MaxChecks = 8;
    TSet<const UFishSpeciesData*> VisibleSpecies;
    const FCandidate* Subject = nullptr;
    int32 Checked = 0;
    for (const FCandidate& C : Candidates)
    {
        if (Checked >= MaxChecks) break;
        ++Checked;
        if (!HasLineOfSight(ViewLocation, C.Fish))
        {
            ++Result.FishBlocked;
            continue;
        }
        ++Result.FishVisible;
        VisibleSpecies.Add(C.Fish->GetSpecies());
        if (!Subject) Subject = &C;
    }
    Result.SpeciesVisible = VisibleSpecies.Num();

    // Scenery is sampled for every shot: it multiplies a fish photo, and a shot of just reef is worth a little
    int32 Coral = 0, Rock = 0, Algae = 0;
    SampleScenery(ViewLocation, Dir, ShotFovDeg, SceneryRange, Coral, Rock, Algae);
    Result.CoralHits = Coral;
    Result.RockHits = Rock;
    Result.AlgaeHits = Algae;
    const float FullHits = static_cast<float>(FMath::Max(1, SceneryFullHits));
    const float CoralFrac = FMath::Clamp(Coral / FullHits, 0.f, 1.f);
    const float RockFrac = FMath::Clamp(Rock / FullHits, 0.f, 1.f);
    const float AlgaeFrac = FMath::Clamp(Algae / FullHits, 0.f, 1.f);

    const UProgressionSubsystem* ScoreProgress = UProgressionSubsystem::Get(this);
    const float ScoreMul = ScoreProgress ? ScoreProgress->GetCameraScoreMultiplier() : 1.f;

    if (Subject)
    {
        const UFishSpeciesData* Sp = Subject->Fish->GetSpecies();
        Result.bHasSubject = true;
        Result.Subject = Subject->Fish;
        Result.Species = Subject->Fish->GetSpecies();
        Result.bNewSpecies = Subject->bNew;
        Result.Centering = Subject->Centering;
        Result.Framing = Subject->Framing;
        Result.Calm = Subject->Calm;

        const float Depth = Subject->Fish->GetDepthCm();
        Result.DepthMultiplier = 1.f + MaxDepthBonus * FMath::Clamp(Depth / FMath::Max(1.f, DepthForMaxBonusCm), 0.f, 1.f);
        Result.GroupMultiplier = 1.f + ExtraFishBonus * FMath::Clamp(Result.FishVisible - 1, 0, MaxExtraFish)
                                     + ExtraSpeciesBonus * FMath::Clamp(Result.SpeciesVisible - 1, 0, MaxExtraSpecies);
        Result.SceneryMultiplier = 1.f + CoralBonus * CoralFrac + RockBonus * RockFrac + AlgaeBonus * AlgaeFrac;
        Result.DangerMultiplier = FMath::Max(1.f, Sp->DangerPhotoMultiplier);
        Result.RepeatMultiplier = Subject->Repeat;

        const float Total = Subject->Base * Result.DepthMultiplier * Result.GroupMultiplier * Result.SceneryMultiplier * Result.DangerMultiplier
                          + (Subject->bNew ? DiscoveryBonus : 0);
        Result.Points = FMath::Max(1, FMath::RoundToInt(Total));
    }
    else if ((Result.FishInFrame == 0 || Result.FishVisible == 0) && ScoreCaveLife(ViewLocation, Dir, Result))
    {
        if (Journal && Result.Points > 0) Journal->AddBonus(Result.Points, Result.CaveLabel);
    }
    else if (Result.FishInFrame == 0 || Result.FishVisible == 0)
    {
        // No fish: a view of living reef is still worth a few points. Needs real coverage so a stray rock does not count.
        const float Raw = SceneryOnlyCoralPoints * CoralFrac + SceneryOnlyRockPoints * RockFrac + SceneryOnlyAlgaePoints * AlgaeFrac;
        if (Raw >= 3.f)
        {
            const float Depth = GetDepthAt(ViewLocation);
            const float DepthMul = 1.f + MaxDepthBonus * FMath::Clamp(Depth / FMath::Max(1.f, DepthForMaxBonusCm), 0.f, 1.f);
            Result.bSceneryOnly = true;
            Result.DepthMultiplier = DepthMul;
            const float Fresh = Journal ? Journal->GetSceneryRepeatMultiplier(ViewLocation) : 1.f;
            Result.RepeatMultiplier = Fresh;
            Result.Points = FMath::Max(1, FMath::RoundToInt(Raw * DepthMul * ScoreMul * Fresh));
        }
    }

    if (Result.bHasSubject)
    {
        UE_LOG(LogPhotoCamera, Log, TEXT("Snap: %s +%d%s (centering %.2f, framing %.2f, calm x%.1f, depth x%.2f, group x%.2f [%d fish, %d species], reef x%.2f [coral %d rock %d algae %d], danger x%.1f) - %d in frame, %d hidden, film %d"),
               *Result.Species->GetLabel(), Result.Points, Result.bNewSpecies ? TEXT(" NEW") : TEXT(""),
               Result.Centering, Result.Framing, Result.Calm, Result.DepthMultiplier, Result.GroupMultiplier,
               Result.FishVisible, Result.SpeciesVisible, Result.SceneryMultiplier, Coral, Rock, Algae, Result.DangerMultiplier,
               Result.FishInFrame, Result.FishBlocked, Result.FilmRemaining);
        if (Journal)
        {
            Journal->RecordPhoto(Result);      // also fills in Result.bNewBest
            Journal->NoteRepeat(Subject->Fish, ScoreProgress ? ScoreProgress->GetFatigueGainMultiplier() : 1.f);
        }
    }
    else if (Result.bSceneryOnly)
    {
        UE_LOG(LogPhotoCamera, Log, TEXT("Snap: reef only +%d (coral %d rock %d algae %d, depth x%.2f), film %d"),
               Result.Points, Coral, Rock, Algae, Result.DepthMultiplier, Result.FilmRemaining);
        if (Journal) { Journal->AddBonus(Result.Points, TEXT("Reef photo")); Journal->NoteScenery(ViewLocation); }
    }
    else
    {
        UE_LOG(LogPhotoCamera, Log, TEXT("Snap: no fish (%d near, %d in frame, %d hidden), film %d"),
               Nearby.Num(), Result.FishInFrame, Result.FishBlocked, Result.FilmRemaining);
    }

    ShowFeedback(Result);
    OnShutter.Broadcast(Result);
    return Result;
}

float UPhotoCameraComponent::GetDepthAt(const FVector& Location) const
{
    if (const UWorld* World = GetWorld())
    {
        if (const UZoneSubsystem* Zones = World->GetSubsystem<UZoneSubsystem>())
        {
            FWaterSample Water;
            if (Zones->QueryWater(Location, Water)) return FMath::Max(0.f, Water.DepthCm);
        }
    }
    return 0.f;
}

void UPhotoCameraComponent::SampleScenery(const FVector& ViewLocation, const FVector& Dir, float FovDeg, float Range,
                                          int32& OutCoral, int32& OutRock, int32& OutAlgae) const
{
    OutCoral = OutRock = OutAlgae = 0;
    UWorld* World = GetWorld();
    if (!World) return;

    // A centre ray, then a ring of 6 at half the frame and a ring of 6 near the edge: 13 samples across the frame
    const FRotationMatrix Basis(Dir.Rotation());
    const FVector Right = Basis.GetScaledAxis(EAxis::Y);
    const FVector Up = Basis.GetScaledAxis(EAxis::Z);
    const float HalfTan = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDeg, 1.f, 150.f) * 0.5f));

    FCollisionQueryParams Params(SCENE_QUERY_STAT(PhotoScenery), /*bTraceComplex=*/false, GetOwner());
    if (const AActor* Holder = GetOwner() ? GetOwner()->GetAttachParentActor() : nullptr) Params.AddIgnoredActor(Holder);
    if (const APlayerController* PC = World->GetFirstPlayerController())
    {
        if (const APawn* Pawn = PC->GetPawn()) Params.AddIgnoredActor(Pawn);
    }

    auto Sample = [&](float X, float Y)
    {
        const FVector Ray = (Dir + Right * (X * HalfTan) + Up * (Y * HalfTan)).GetSafeNormal();
        FHitResult Hit;
        if (!World->LineTraceSingleByChannel(Hit, ViewLocation, ViewLocation + Ray * Range, ECC_Visibility, Params)) return;
        const UStaticMeshComponent* Comp = Cast<UStaticMeshComponent>(Hit.GetComponent());
        const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
        if (!Mesh) return;
        const FString Name = Mesh->GetName();
        if (Name.Contains(TEXT("Coral")) || Name.Contains(TEXT("Lobata")) || Name.Contains(TEXT("Pocillopora")) || Name.Contains(TEXT("Compressa")))
        {
            ++OutCoral;
        }
        else if (Name.Contains(TEXT("Sargassum")) || Name.Contains(TEXT("Dictyota")) || Name.Contains(TEXT("Algae")))
        {
            ++OutAlgae;
        }
        else if (Name.Contains(TEXT("Rock")) || Name.Contains(TEXT("Boulder")) || Name.Contains(TEXT("Stone")) || Name.Contains(TEXT("Cliff")))
        {
            ++OutRock;
        }
    };

    Sample(0.f, 0.f);
    for (int32 i = 0; i < 6; ++i)
    {
        const float A = i * (2.f * PI / 6.f);
        Sample(FMath::Cos(A) * 0.5f, FMath::Sin(A) * 0.5f);
        Sample(FMath::Cos(A + 0.5f) * 0.9f, FMath::Sin(A + 0.5f) * 0.9f);
    }
}

float UPhotoCameraComponent::ScoreFish(const AFishBase* Fish, const FVector& ViewLocation, const FVector& ViewDirection,
                                       float& OutCentering, float& OutFraming, float& OutCalm) const
{
    const UFishSpeciesData* Species = Fish->GetSpecies();
    const float HalfFovRad = FMath::DegreesToRadians(ShotFovDeg * 0.5f);

    const FVector ToFish = GetFishCenter(Fish) - ViewLocation;
    const float Dist = FMath::Max(1.f, ToFish.Size());

    // Centering: 1 dead centre, EdgeCentering at the edge of the cone
    const float Cos = FMath::Clamp(FVector::DotProduct(ToFish / Dist, ViewDirection), -1.f, 1.f);
    const float EdgeFraction = FMath::Clamp(FMath::Acos(Cos) / HalfFovRad, 0.f, 1.f);
    OutCentering = FMath::Lerp(1.f, EdgeCentering, EdgeFraction);

    // Framing: how much of the frame the fish fills. The frame's half-width at that distance is
    // Dist x tan(half FOV); the fish's size is its bounds radius.
    const float Fill = GetFishRadius(Fish) / FMath::Max(1.f, Dist * FMath::Tan(HalfFovRad));
    if (Fill > 1.f)
    {
        OutFraming = FMath::Clamp(1.f / Fill, 0.5f, 1.f);         // too close: the fish spills out of frame
    }
    else if (Fill >= IdealFrameFill)
    {
        OutFraming = 1.f;
    }
    else
    {
        OutFraming = FMath::Max(MinFraming, Fill / IdealFrameFill);   // too far: a speck
    }

    // Calm: a fish that isn't fleeing earns the bonus
    const bool bFleeing = Fish->Steering && Fish->Steering->IsFleeing();
    OutCalm = bFleeing ? 1.f : CalmBonus;

    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const float ScoreMul = Progress ? Progress->GetCameraScoreMultiplier() : 1.f;
    return Species->BasePhotoValue * GetRarityMultiplier(Fish) * OutCentering * OutFraming * OutCalm * ScoreMul;
}

float UPhotoCameraComponent::GetRarityMultiplier(const AFishBase* Fish) const
{
    switch (Fish->GetSpecies()->Rarity)
    {
    case EFishRarity::Rare:     return RareMultiplier;
    case EFishRarity::Uncommon: return UncommonMultiplier;
    default:                    return CommonMultiplier;
    }
}

bool UPhotoCameraComponent::HasLineOfSight(const FVector& From, const AFishBase* Fish) const
{
    // Visibility channel, like the spawner's seabed check: landscape, rocks and coral block it,
    // volumes don't. Fish have no collision, so other fish never block the shot.
    // Ignore the camera itself and whoever is holding it (the swimmer's pawn).
    FCollisionQueryParams Params(SCENE_QUERY_STAT(PhotoLineOfSight), /*bTraceComplex=*/false, GetOwner());
    Params.AddIgnoredActor(Fish);
    if (const AActor* Holder = GetOwner() ? GetOwner()->GetAttachParentActor() : nullptr)
    {
        Params.AddIgnoredActor(Holder);
    }
    if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
    {
        if (const APawn* Pawn = PC->GetPawn()) Params.AddIgnoredActor(Pawn);
    }
    FHitResult Hit;
    return !GetWorld()->LineTraceSingleByChannel(Hit, From, GetFishCenter(Fish), ECC_Visibility, Params);
}

void UPhotoCameraComponent::ShowFeedback(const FPhotoResult& Result)
{
    const UPhotoCameraSettings* S = GetSettings();
    FString Text;
    FColor Color;
    if (Result.bOutOfFilm)
    {
        Text = TEXT("Out of film");
        Color = FColor::Red;
        PlayHaptic(0.15f, 0.04f);
    }
    else if (Result.bHasSubject)
    {
        Text = FString::Printf(TEXT("%s  +%d"), *Result.Species->GetLabel(), Result.Points);
        if (Result.bNewSpecies) Text += TEXT("\nNEW SPECIES!");
        FString Bonus;
        auto AddBonus = [&Bonus](const TCHAR* Name, float Mult)
        {
            if (Mult > 1.04f) Bonus += FString::Printf(TEXT("%s x%.1f  "), Name, Mult);
        };
        AddBonus(TEXT("Depth"), Result.DepthMultiplier);
        AddBonus(TEXT("Group"), Result.GroupMultiplier);
        AddBonus(TEXT("Reef"), Result.SceneryMultiplier);
        AddBonus(TEXT("DANGER"), Result.DangerMultiplier);
        if (Result.RepeatMultiplier < 0.96f) Bonus += FString::Printf(TEXT("Seen it x%.2f  "), Result.RepeatMultiplier);
        if (!Bonus.IsEmpty()) Text += TEXT("\n") + Bonus.TrimEnd();
        Color = Result.bNewSpecies ? FColor::Yellow : FColor::Green;
        PlayHaptic(S->ShutterHapticAmplitude, S->ShutterHapticSeconds);
    }
    else if (!Result.CaveLabel.IsEmpty())
    {
        if (Result.Points > 0)
        {
            Text = FString::Printf(TEXT("%s  +%d\nNEW FIND!"), *Result.CaveLabel, Result.Points);
            if (Result.DepthMultiplier > 1.04f) Text += FString::Printf(TEXT("  Depth x%.1f"), Result.DepthMultiplier);
            Color = FColor::Yellow;
            PlayHaptic(S->ShutterHapticAmplitude, S->ShutterHapticSeconds);
        }
        else
        {
            Text = FString::Printf(TEXT("%s\nAlready logged"), *Result.CaveLabel);
            Color = FColor(200, 200, 200);
            PlayHaptic(S->ShutterHapticAmplitude * 0.4f, S->ShutterHapticSeconds * 0.5f);
        }
    }
    else if (Result.bSceneryOnly)
    {
        Text = FString::Printf(TEXT("Reef photo  +%d"), Result.Points);
        if (Result.DepthMultiplier > 1.04f) Text += FString::Printf(TEXT("\nDepth x%.1f"), Result.DepthMultiplier);
        if (Result.RepeatMultiplier < 0.96f) Text += FString::Printf(TEXT("\nSame spot x%.2f"), Result.RepeatMultiplier);
        Color = FColor(120, 220, 255);
        PlayHaptic(S->ShutterHapticAmplitude * 0.7f, S->ShutterHapticSeconds);
    }
    else
    {
        Text = Result.FishBlocked > 0 ? TEXT("Fish hidden") : TEXT("No fish in frame");
        Color = FColor(200, 200, 200);
        PlayHaptic(S->ShutterHapticAmplitude * 0.4f, S->ShutterHapticSeconds * 0.5f);
    }
    if (Result.FilmRemaining >= 0 && !Result.bOutOfFilm)
    {
        Text += FString::Printf(TEXT("\n%d left"), Result.FilmRemaining);
    }

    // The result goes to the dive watch on the wrist, not floating in the water. The first line (what and how many points)
    // plus a NEW tag; the long bonus lines are dropped. Floating text stays only if there is no watch (desktop tests).
    UDiveWatch* Watch = nullptr;
    if (const AVRSwimPawn* Swimmer = Cast<AVRSwimPawn>(UGameplayStatics::GetPlayerPawn(this, 0))) Watch = Swimmer->Watch;
    if (Watch)
    {
        TArray<FString> Lines;
        Text.ParseIntoArray(Lines, TEXT("\n"), true);
        FString Short = Lines.Num() > 0 ? Lines[0].Replace(TEXT("  "), TEXT(" ")) : Text;
        if (Lines.Num() > 1 && Lines[1].StartsWith(TEXT("NEW"))) Short += TEXT("\nNEW!");
        Watch->ShowAlert(Short, Color, 4.f);
    }
    else if (FeedbackText)
    {
        FeedbackText->SetText(FText::FromString(Text));
        FeedbackText->SetTextRenderColor(Color);
        FeedbackText->SetWorldSize(FeedbackTextSize);
        FeedbackText->SetRelativeLocation(FeedbackOffset);
        FeedbackText->SetHiddenInGame(false);
        bFeedbackVisible = true;
        FeedbackHideTime = GetWorld()->GetTimeSeconds() + FeedbackSeconds;
        RefreshTickState();      // tick while the text is up, to keep it facing the player
    }

    // Flat screen copy for desktop testing (doesn't show in the headset). Only with Swim.Debug on, so it
    // never appears on an exhibit's mirror monitor.
    if (GEngine && SwimDebug::IsEnabled())
    {
        GEngine->AddOnScreenDebugMessage(-1, FeedbackSeconds, Color, Text.Replace(TEXT("\n"), TEXT("  ")));
    }
}

void UPhotoCameraComponent::PlayHaptic(float Amplitude, float Seconds)
{
    // The camera is its own actor, so buzz the local player's controller directly
    APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || Amplitude <= 0.f || Seconds <= 0.f) return;

    PC->SetHapticsByValue(1.f, Amplitude, HapticHand);
    GetWorld()->GetTimerManager().SetTimer(HapticTimer, FTimerDelegate::CreateUObject(this, &UPhotoCameraComponent::StopHaptic),
                                           Seconds, false);
}

void UPhotoCameraComponent::StopHaptic()
{
    if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
    {
        PC->SetHapticsByValue(0.f, 0.f, HapticHand);
    }
}

void UPhotoCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    UWorld* World = GetWorld();
    if (!World) return;

    // Feedback text: face the player's eyes, hide after FeedbackSeconds
    if (FeedbackText && bFeedbackVisible)
    {
        if (World->GetTimeSeconds() >= FeedbackHideTime)
        {
            FeedbackText->SetHiddenInGame(true);
            bFeedbackVisible = false;
            RefreshTickState();
        }
        else if (const APlayerController* PC = World->GetFirstPlayerController())
        {
            if (PC->PlayerCameraManager)
            {
                // Text faces +X, so point +X at the camera
                FRotator Facing = (PC->PlayerCameraManager->GetCameraLocation() - FeedbackText->GetComponentLocation()).Rotation();
                Facing.Roll = 0.f;
                FeedbackText->SetWorldRotation(Facing);
            }
        }
    }

    // The lens cone, so aiming is easy to check (Swim.Debug 1). Lines render in VR.
    if (bShowDebugCone && SwimDebug::IsEnabled())
    {
        const UPhotoCameraSettings* S = GetSettings();
        const float HalfFovRad = FMath::DegreesToRadians(S->FieldOfViewDeg * 0.5f);
        DrawDebugCone(World, GetComponentLocation(), GetForwardVector(), S->MaxRange, HalfFovRad, HalfFovRad, 16,
                      IsReady() ? FColor(255, 255, 255) : FColor::Red, false, -1.f, 0, 0.5f);
    }
}

// ---- Console commands: Photo.Snap, Photo.Reload ----
namespace
{
    // Typed in the editor's Output Log, a command can get the editor world; find the Play world
    UWorld* FindPhotoPlayWorld(UWorld* Given)
    {
        if (Given && (Given->WorldType == EWorldType::PIE || Given->WorldType == EWorldType::Game)) return Given;
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                if (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
                {
                    if (UWorld* W = Context.World()) return W;
                }
            }
        }
        return nullptr;
    }

    // The camera is a separate actor (held, holstered or floating), so look for any lens in this world
    UPhotoCameraComponent* FindLens(UWorld* World)
    {
        for (TObjectIterator<UPhotoCameraComponent> It; It; ++It)
        {
            if (It->GetWorld() == World && It->IsRegistered()) return *It;
        }
        return nullptr;
    }
}

// Takes a photo from the player's view (the headset in VR, the viewport on desktop),
// so scoring can be tested without holding up a controller.
static FAutoConsoleCommandWithWorld GPhotoSnapCommand(
    TEXT("Photo.Snap"),
    TEXT("Takes a photo with the player's camera, aimed along the player's view"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* Given)
    {
        UWorld* World = FindPhotoPlayWorld(Given);
        const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
        UPhotoCameraComponent* Lens = World ? FindLens(World) : nullptr;
        if (!Lens || !PC || !PC->PlayerCameraManager)
        {
            UE_LOG(LogPhotoCamera, Warning, TEXT("Photo.Snap: run it while playing, with a photo camera in the level (the swim pawn spawns one)."));
            return;
        }
        Lens->TakePhotoFrom(PC->PlayerCameraManager->GetCameraLocation(),
                            PC->PlayerCameraManager->GetCameraRotation().Vector());
    }));

static FAutoConsoleCommandWithWorld GPhotoReloadCommand(
    TEXT("Photo.Reload"),
    TEXT("Refills the camera's film"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* Given)
    {
        UWorld* World = FindPhotoPlayWorld(Given);
        if (UPhotoCameraComponent* Lens = World ? FindLens(World) : nullptr)
        {
            Lens->ReloadFilm();
            UE_LOG(LogPhotoCamera, Log, TEXT("Photo.Reload: film %d"), Lens->GetFilmRemaining());
        }
        else
        {
            UE_LOG(LogPhotoCamera, Warning, TEXT("Photo.Reload: run it while playing."));
        }
    }));


bool UPhotoCameraComponent::ScoreCaveLife(const FVector& ViewLocation, const FVector& Dir, FPhotoResult& Result) const
{
    UWorld* World = GetWorld();
    if (!World) return false;

    struct FKind { const TCHAR* Key; const TCHAR* Label; int32 Value; int32 MinHits; };
    static const FKind Kinds[] = {
        { TEXT("SM_Dec_Crystal_A"), TEXT("Crystal cluster"), 15, 2 },
        { TEXT("SM_Dec_Crystal_B"), TEXT("Deep crystal"), 20, 2 },
        { TEXT("SM_Dec_Stalactite"), TEXT("Stalactites"), 8, 2 },
        { TEXT("SM_Dec_Stalagmite"), TEXT("Stalagmites"), 8, 2 },
        { TEXT("SM_Dec_TubeWorms"), TEXT("Tube worms"), 25, 1 },
        { TEXT("SM_Dec_SeaFan"), TEXT("Sea fan"), 20, 1 },
        { TEXT("SM_Dec_Anemone"), TEXT("Cave anemone"), 25, 1 },
        { TEXT("SM_Dec_Mushroom"), TEXT("Glow mushrooms"), 20, 1 },
        { TEXT("SM_Dec_Jelly"), TEXT("Cave jellyfish"), 40, 1 },
        { TEXT("SM_Dec_Fish"), TEXT("Cave fish"), 35, 1 },
        { TEXT("SM_Dec_Basalt"), TEXT("Basalt columns"), 10, 2 },
        { TEXT("SM_Dec_Obsidian"), TEXT("Obsidian"), 12, 2 },
        { TEXT("SM_Dec_Vent"), TEXT("Thermal vent"), 30, 1 },
    };

    FString BestKey, BestLabel;
    int32 BestValue = 0;

    // 1. Cave creatures inside the cone with a clear line to them
    const float CosHalf = FMath::Cos(FMath::DegreesToRadians(ShotFovDeg * 0.5f));
    FCollisionQueryParams Params(SCENE_QUERY_STAT(PhotoCave), false, GetOwner());
    if (const AActor* Holder = GetOwner() ? GetOwner()->GetAttachParentActor() : nullptr) Params.AddIgnoredActor(Holder);
    if (const APlayerController* PC = World->GetFirstPlayerController())
    {
        if (const APawn* Pawn = PC->GetPawn()) Params.AddIgnoredActor(Pawn);
    }
    for (TActorIterator<ACaveCreature> It(World); It; ++It)
    {
        ACaveCreature* C = *It;
        if (!C || C->IsHidden() || !C->CanBeSpeared()) continue;      // gone or already dead
        const FVector To = C->GetActorLocation() - ViewLocation;
        const float Dist = To.Size();
        if (Dist < 1.f || Dist > 3500.f || FVector::DotProduct(To / Dist, Dir) < CosHalf) continue;
        FHitResult Hit;
        if (World->LineTraceSingleByChannel(Hit, ViewLocation, C->GetActorLocation(), ECC_Visibility, Params) && Hit.GetActor() != C) continue;
        const TCHAR* Key = TEXT("Eel"); int32 Val = 150;
        if (C->Kind == ECaveCreatureKind::Stalker) { Key = TEXT("Stalker"); Val = 250; }
        else if (C->Kind == ECaveCreatureKind::Lurker) { Key = TEXT("Lurker"); Val = 300; }
        if (Val > BestValue) { BestValue = Val; BestKey = Key; BestLabel = Key; }
    }

    // 2. Flora and small fauna: a fan of rays, count hits per decor mesh
    if (BestValue == 0)
    {
        const FRotationMatrix Basis(Dir.Rotation());
        const FVector Right = Basis.GetScaledAxis(EAxis::Y);
        const FVector Up = Basis.GetScaledAxis(EAxis::Z);
        const float HalfTan = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(ShotFovDeg, 1.f, 150.f) * 0.5f));
        TArray<int32> Hits;
        Hits.Init(0, UE_ARRAY_COUNT(Kinds));
        auto Sample = [&](float X, float Y)
        {
            const FVector Ray = (Dir + Right * (X * HalfTan) + Up * (Y * HalfTan)).GetSafeNormal();
            FHitResult Hit;
            if (!World->LineTraceSingleByChannel(Hit, ViewLocation, ViewLocation + Ray * 3500.f, ECC_Visibility, Params)) return;
            const UStaticMeshComponent* Comp = Cast<UStaticMeshComponent>(Hit.GetComponent());
            const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
            if (!Mesh) return;
            const FString Name = Mesh->GetName();
            for (int32 i = 0; i < UE_ARRAY_COUNT(Kinds); ++i)
            {
                if (Name == Kinds[i].Key) { ++Hits[i]; break; }
            }
        };
        Sample(0.f, 0.f);
        for (int32 i = 0; i < 8; ++i)
        {
            const float A = i * (2.f * PI / 8.f);
            Sample(FMath::Cos(A) * 0.25f, FMath::Sin(A) * 0.25f);
            Sample(FMath::Cos(A + 0.4f) * 0.6f, FMath::Sin(A + 0.4f) * 0.6f);
        }
        for (int32 i = 0; i < UE_ARRAY_COUNT(Kinds); ++i)
        {
            if (Hits[i] >= Kinds[i].MinHits && Kinds[i].Value > BestValue)
            {
                BestValue = Kinds[i].Value; BestKey = Kinds[i].Key; BestLabel = Kinds[i].Label;
            }
        }
    }
    if (BestValue == 0) return false;

    // Deeper pays more: x1 at the surface up to x4 at the bottom of the pit
    const float DepthCm = GetDepthAt(ViewLocation);
    const float DepthMul = 1.f + 3.f * FMath::Clamp(DepthCm / 131300.f, 0.f, 1.f);
    const FString Section = TEXT("CavePhotos");
    bool bSeen = false;
    if (GConfig) GConfig->GetBool(*Section, *BestKey, bSeen, GGameUserSettingsIni);

    Result.CaveLabel = BestLabel;
    Result.bSceneryOnly = true;
    Result.DepthMultiplier = DepthMul;
    Result.bCaveNew = !bSeen;
    Result.Points = bSeen ? 0 : FMath::Max(1, FMath::RoundToInt(BestValue * DepthMul));
    if (!bSeen && GConfig)
    {
        GConfig->SetBool(*Section, *BestKey, true, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
    UE_LOG(LogPhotoCamera, Log, TEXT("Snap: cave life %s +%d (depth x%.2f)%s"), *BestLabel, Result.Points, DepthMul, bSeen ? TEXT(" already logged") : TEXT(" NEW"));
    return true;
}

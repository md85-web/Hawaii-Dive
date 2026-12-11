#include "PhotoCameraComponent.h"
#include "PhotoCameraSettings.h"
#include "PhotoJournalSubsystem.h"
#include "FishBase.h"
#include "FishSpeciesData.h"
#include "FishRegistrySubsystem.h"
#include "FishSteeringComponent.h"
#include "SwimDebug.h"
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
    return World && World->GetTimeSeconds() - LastPhotoTime >= GetSettings()->Cooldown;
}

int32 UPhotoCameraComponent::GetFilmRemaining() const
{
    return GetSettings()->FilmCount > 0 ? FilmRemaining : -1;
}

void UPhotoCameraComponent::ReloadFilm()
{
    FilmRemaining = GetSettings()->FilmCount;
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

    // 1. Everything in range (a sphere), then 2. only what is inside the cone.
    //    Comparing cosines avoids an acos per fish: inside when cos(angle) >= cos(half FOV).
    TArray<AFishBase*> Nearby;
    if (Registry) Registry->GetFishNear(ViewLocation, S->MaxRange, Nearby);

    const float CosHalfFov = FMath::Cos(FMath::DegreesToRadians(ShotFovDeg * 0.5f));

    struct FCandidate
    {
        AFishBase* Fish = nullptr;
        float Points = 0.f;      // discovery bonus included, so a new species wins a tie-break
        float Centering = 0.f;
        float Framing = 0.f;
        float Calm = 1.f;
        bool bNew = false;
    };
    TArray<FCandidate> Candidates;

    for (AFishBase* Fish : Nearby)
    {
        if (!Fish || !Fish->GetSpecies()) continue;

        const FVector ToFish = GetFishCenter(Fish) - ViewLocation;
        const float Dist = ToFish.Size();
        if (Dist < 1.f || Dist > S->MaxRange) continue;
        if (FVector::DotProduct(ToFish / Dist, Dir) < CosHalfFov) continue;

        FCandidate& C = Candidates.AddDefaulted_GetRef();
        C.Fish = Fish;
        C.Points = ScoreFish(Fish, ViewLocation, Dir, C.Centering, C.Framing, C.Calm);
        C.bNew = Journal && !Journal->IsDiscovered(Fish->GetSpecies());
        if (C.bNew) C.Points += DiscoveryBonus;
    }
    Result.FishInFrame = Candidates.Num();

    // 3. Best first; the first one the lens can actually see is the subject.
    //    Only traces until it finds one, so a crowded frame costs a trace or two, not one per fish.
    Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Points > B.Points; });
    for (const FCandidate& C : Candidates)
    {
        if (!HasLineOfSight(ViewLocation, C.Fish))
        {
            ++Result.FishBlocked;
            continue;
        }
        Result.bHasSubject = true;
        Result.Subject = C.Fish;
        Result.Species = C.Fish->GetSpecies();
        Result.Points = FMath::Max(1, FMath::RoundToInt(C.Points));
        Result.bNewSpecies = C.bNew;
        Result.Centering = C.Centering;
        Result.Framing = C.Framing;
        Result.Calm = C.Calm;
        break;
    }

    if (Result.bHasSubject)
    {
        UE_LOG(LogPhotoCamera, Log, TEXT("Snap: %s +%d%s (centering %.2f, framing %.2f, calm x%.1f) - %d in frame, %d hidden, film %d"),
               *Result.Species->GetLabel(), Result.Points, Result.bNewSpecies ? TEXT(" NEW") : TEXT(""),
               Result.Centering, Result.Framing, Result.Calm, Result.FishInFrame, Result.FishBlocked, Result.FilmRemaining);
        if (Journal) Journal->RecordPhoto(Result);      // also fills in Result.bNewBest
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

    return Species->BasePhotoValue * GetRarityMultiplier(Fish) * OutCentering * OutFraming * OutCalm;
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
        Color = Result.bNewSpecies ? FColor::Yellow : FColor::Green;
        PlayHaptic(S->ShutterHapticAmplitude, S->ShutterHapticSeconds);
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

    if (FeedbackText)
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

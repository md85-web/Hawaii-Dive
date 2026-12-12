#include "WaterSoundscape.h"
#include "SwimMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"

static TAutoConsoleVariable<float> CVarMaster(TEXT("WaterSound.Volume"), 1.f, TEXT("Master volume 0..1"));
static TAutoConsoleVariable<float> CVarMusic(TEXT("WaterSound.Music"), 1.f, TEXT("Music volume scale 0..1"));

UWaterSoundscape::UWaterSoundscape()
{
    PrimaryComponentTick.bCanEverTick = true;

    auto Find = [](const TCHAR* Name) -> USoundBase*
    {
        ConstructorHelpers::FObjectFinder<USoundBase> F(Name);
        return F.Succeeded() ? F.Object : nullptr;
    };
    WavesSound = Find(TEXT("/Game/Audio/SFX/amb_waves_loop.amb_waves_loop"));
    UnderSound = Find(TEXT("/Game/Audio/SFX/amb_underwater_loop.amb_underwater_loop"));
    BubbleLoopSound = Find(TEXT("/Game/Audio/SFX/amb_bubbles_loop.amb_bubbles_loop"));
    for (int32 i = 1; i <= 4; ++i) SandSteps.Add(Find(*FString::Printf(TEXT("/Game/Audio/SFX/sfx_step_sand_%d.sfx_step_sand_%d"), i, i)));
    for (int32 i = 1; i <= 3; ++i) WadeSteps.Add(Find(*FString::Printf(TEXT("/Game/Audio/SFX/sfx_step_wade_%d.sfx_step_wade_%d"), i, i)));
    for (int32 i = 1; i <= 2; ++i) SplashIn.Add(Find(*FString::Printf(TEXT("/Game/Audio/SFX/splash_in_%d.splash_in_%d"), i, i)));
    SplashOut.Add(Find(TEXT("/Game/Audio/SFX/splash_out_1.splash_out_1")));
    for (int32 i = 1; i <= 3; ++i) Bubbles.Add(Find(*FString::Printf(TEXT("/Game/Audio/SFX/sfx_bubble_%d.sfx_bubble_%d"), i, i)));
}

float UWaterSoundscape::Master() const { return FMath::Clamp(CVarMaster.GetValueOnGameThread(), 0.f, 1.f); }

void UWaterSoundscape::BeginPlay()
{
    Super::BeginPlay();
    UWorld* World = GetWorld();
    AActor* Owner = GetOwner();
    if (!World || !Owner) return;

    Swim = Owner->FindComponentByClass<USwimMovementComponent>();
    if (Swim)
    {
        Swim->OnFootstep.AddDynamic(this, &UWaterSoundscape::HandleFootstep);
        Swim->OnEnteredWater.AddDynamic(this, &UWaterSoundscape::HandleEnteredWater);
        Swim->OnExitedWater.AddDynamic(this, &UWaterSoundscape::HandleExitedWater);
    }

    auto Start = [&](USoundBase* S) -> UAudioComponent*
    {
        if (!S) return nullptr;
        UAudioComponent* C = UGameplayStatics::SpawnSound2D(World, S, 0.f, 1.f, 0.f, nullptr, false, false);
        if (C) { C->bAutoDestroy = false; C->SetLowPassFilterEnabled(true); C->SetLowPassFilterFrequency(20000.f); }
        return C;
    };
    BuildPlaylist();
    PlayNextSong();
    UnderComp = Start(UnderSound);
    BubbleLoopComp = Start(BubbleLoopSound);
    bWaves = World->GetMapName().Contains(WaveLevelNameContains);
    if (bWaves) WavesComp = Start(WavesSound);
    NextBubble = FMath::RandRange(2.f, 5.f);
}

void UWaterSoundscape::EndPlay(const EEndPlayReason::Type Reason)
{
    for (UAudioComponent* C : { Slots[0].Comp.Get(), Slots[1].Comp.Get(), WavesComp.Get(), UnderComp.Get(), BubbleLoopComp.Get() })
        if (C) C->Stop();
    Super::EndPlay(Reason);
}

void UWaterSoundscape::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    StartMute = FMath::Max(StartMute - DeltaTime, 0.f);

    const bool bUnder = Swim && Swim->IsInWater();
    UnderBlend = FMath::FInterpTo(UnderBlend, bUnder ? 1.f : 0.f, DeltaTime, 2.5f);
    const float M = Master();
    const float LP = FMath::Lerp(20000.f, 650.f, UnderBlend);

    LevelFade = LevelFadeInSeconds > 0.f ? FMath::Min(LevelFade + DeltaTime / LevelFadeInSeconds, 1.f) : 1.f;
    const float LF = LevelFade * LevelFade * (3.f - 2.f * LevelFade);   // smoothstep
    TickMusic(DeltaTime);
    for (FSongSlot& S : Slots)
        if (UAudioComponent* C = S.Comp.Get())
        {
            C->SetVolumeMultiplier(M * LF * S.Gain * MusicVolume * CVarMusic.GetValueOnGameThread() * FMath::Lerp(1.f, 0.7f, UnderBlend));
            C->SetLowPassFilterFrequency(FMath::Lerp(20000.f, 1800.f, UnderBlend));
        }
    if (WavesComp)
    {
        WavesComp->SetVolumeMultiplier(M * LF * WaveVolume * FMath::Lerp(1.f, 0.35f, UnderBlend));
        WavesComp->SetLowPassFilterFrequency(LP);
    }
    if (UnderComp) UnderComp->SetVolumeMultiplier(M * LF * UnderwaterVolume * UnderBlend);
    if (BubbleLoopComp) BubbleLoopComp->SetVolumeMultiplier(M * LF * UnderwaterVolume * 0.6f * UnderBlend);

    if (UnderBlend > 0.6f)
    {
        NextBubble -= DeltaTime;
        if (NextBubble <= 0.f)
        {
            NextBubble = FMath::RandRange(2.5f, 7.f);
            PlayOneShot(Bubbles, SfxVolume * 0.5f);
        }
    }
}

void UWaterSoundscape::PlayOneShot(const TArray<TObjectPtr<USoundBase>>& Set, float Volume)
{
    if (StartMute > 0.f || Set.Num() == 0) return;
    USoundBase* S = Set[FMath::RandRange(0, Set.Num() - 1)];
    if (S) UGameplayStatics::PlaySound2D(this, S, Volume * Master(), FMath::RandRange(0.92f, 1.08f));
}

void UWaterSoundscape::HandleFootstep(bool bInWaterStep) { PlayOneShot(bInWaterStep ? WadeSteps : SandSteps, SfxVolume); }
void UWaterSoundscape::HandleEnteredWater() { PlayOneShot(SplashIn, SfxVolume); }
void UWaterSoundscape::HandleExitedWater() { PlayOneShot(SplashOut, SfxVolume * 0.8f); }

void UWaterSoundscape::BuildPlaylist()
{
    Playlist.Reset();
    FAssetRegistryModule& Reg = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
    TArray<FAssetData> Assets;
    Reg.Get().GetAssetsByPath(FName(*PlaylistPath), Assets, true);
    for (const FAssetData& A : Assets)
        if (A.GetClass() && A.GetClass()->IsChildOf(USoundBase::StaticClass()))
            Playlist.Add(TSoftObjectPtr<USoundBase>(A.GetSoftObjectPath()));
    Order.Reset();
    for (int32 i = 0; i < Playlist.Num(); ++i) Order.Add(i);
    for (int32 i = Order.Num() - 1; i > 0; --i) Order.Swap(i, FMath::RandRange(0, i));
    OrderPos = 0;
}

void UWaterSoundscape::PlayNextSong()
{
    bNextQueued = false;
    if (Playlist.Num() == 0) return;
    const TSoftObjectPtr<USoundBase> Song = Playlist[Order[OrderPos]];
    OrderPos = (OrderPos + 1) % Order.Num();
    if (OrderPos == 0 && Order.Num() > 1)
    {
        const int32 Last = Order.Last();
        for (int32 i = Order.Num() - 1; i > 0; --i) Order.Swap(i, FMath::RandRange(0, i));
        if (Order[0] == Last) Order.Swap(0, Order.Num() - 1);   // never repeat the song just played
    }
    UWorld* World = GetWorld();
    if (!World) return;
    TWeakObjectPtr<UWaterSoundscape> Weak(this);
    UAssetManager::GetStreamableManager().RequestAsyncLoad(Song.ToSoftObjectPath(), FStreamableDelegate::CreateLambda([Weak, Song]()
    {
        UWaterSoundscape* Self = Weak.Get();
        USoundBase* Snd = Song.Get();
        if (!Self || !Snd || !Self->GetWorld()) return;
        // the previous song fades out; this one takes the other slot and fades in
        if (FSongSlot& Old = Self->Slots[Self->CurSlot]; Old.bActive) Old.bFadingOut = true;
        Self->CurSlot = 1 - Self->CurSlot;
        FSongSlot& S = Self->Slots[Self->CurSlot];
        if (UAudioComponent* Prev = S.Comp.Get()) Prev->Stop();
        UAudioComponent* C = UGameplayStatics::SpawnSound2D(Self->GetWorld(), Snd, 0.f, 1.f, 0.f, nullptr, false, false);
        if (C) { C->bAutoDestroy = false; C->SetLowPassFilterEnabled(true); C->SetLowPassFilterFrequency(20000.f); }
        S.Comp = C; S.Gain = 0.f; S.Elapsed = 0.f; S.Duration = Snd->GetDuration(); S.bFadingOut = false; S.bActive = C != nullptr;
    }));
}

void UWaterSoundscape::TickMusic(float DeltaTime)
{
    const float Xf = FMath::Max(SongCrossfadeSeconds, 0.1f);
    for (int32 i = 0; i < 2; ++i)
    {
        FSongSlot& S = Slots[i];
        if (!S.bActive) continue;
        S.Elapsed += DeltaTime;
        if (S.bFadingOut)
        {
            S.Gain = FMath::Max(S.Gain - DeltaTime / Xf, 0.f);
            if (S.Gain <= 0.f) { if (UAudioComponent* C = S.Comp.Get()) C->Stop(); S.bActive = false; }
        }
        else
        {
            S.Gain = FMath::Min(S.Gain + DeltaTime / Xf, 1.f);
            // time for the next song: start it now so the two overlap
            if (i == CurSlot && !bNextQueued && S.Duration > 0.f && S.Elapsed >= S.Duration - Xf)
            {
                bNextQueued = true;
                if (Playlist.Num() > 1) PlayNextSong();   // with one song, it just plays through and restarts below
                else if (S.Elapsed >= S.Duration) { S.bActive = false; PlayNextSong(); }
            }
        }
    }
    // single-song playlist: restart once finished
    if (Playlist.Num() == 1 && !Slots[CurSlot].bActive && !bNextQueued) PlayNextSong();
}

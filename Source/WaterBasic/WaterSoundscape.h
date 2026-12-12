#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WaterSoundscape.generated.h"

class USoundBase;
class UAudioComponent;
class USwimMovementComponent;

// All of the game's audio for the swimmer: music, beach waves, underwater ambience and bubbles,
// footsteps and splashes. Lives on the pawn and listens to the swim movement component.
// Console: WaterSound.Volume 0..1 (master), WaterSound.Music 0..1
UCLASS(ClassGroup = (Audio), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UWaterSoundscape : public UActorComponent
{
    GENERATED_BODY()

public:
    UWaterSoundscape();

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0", ClampMax = "1"))
    float MusicVolume = 0.45f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0", ClampMax = "1"))
    float WaveVolume = 0.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0", ClampMax = "1"))
    float UnderwaterVolume = 0.35f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0", ClampMax = "1"))
    float SfxVolume = 0.7f;

    // Fade-in at the start of every level, so nothing pops on while the map loads
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0"))
    float LevelFadeInSeconds = 4.f;

    // Songs overlap by this long when one ends and the next starts
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0"))
    float SongCrossfadeSeconds = 6.f;

    // Every sound wave in this content folder joins the music playlist (shuffled)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
    FString PlaylistPath = TEXT("/Game/Audio/Playlist");

    // Beach waves play only in levels whose name contains this
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
    FString WaveLevelNameContains = TEXT("Hub");

private:
    UFUNCTION() void HandleFootstep(bool bInWaterStep);
    UFUNCTION() void HandleEnteredWater();
    UFUNCTION() void HandleExitedWater();

    void PlayOneShot(const TArray<TObjectPtr<USoundBase>>& Set, float Volume);
    float Master() const;

    void BuildPlaylist();
    void PlayNextSong();
    void TickMusic(float DeltaTime);

    struct FSongSlot { TWeakObjectPtr<UAudioComponent> Comp; float Gain = 0.f; float Elapsed = 0.f; float Duration = 0.f; bool bFadingOut = false; bool bActive = false; };
    FSongSlot Slots[2];
    int32 CurSlot = 0;
    bool bNextQueued = false;
    TArray<TSoftObjectPtr<USoundBase>> Playlist;
    TArray<int32> Order;
    int32 OrderPos = 0;
    float LevelFade = 0.f;

    TObjectPtr<USoundBase> MusicSound, WavesSound, UnderSound, BubbleLoopSound;
    TArray<TObjectPtr<USoundBase>> SandSteps, WadeSteps, SplashIn, SplashOut, Bubbles;

    UPROPERTY() TObjectPtr<UAudioComponent> WavesComp;
    UPROPERTY() TObjectPtr<UAudioComponent> UnderComp;
    UPROPERTY() TObjectPtr<UAudioComponent> BubbleLoopComp;
    UPROPERTY() TObjectPtr<USwimMovementComponent> Swim;

    float UnderBlend = 0.f;
    float StartMute = 1.5f;
    float NextBubble = 2.f;
    bool bWaves = false;
};

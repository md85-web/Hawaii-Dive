#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CaveContent.generated.h"

class AVRSwimPawn;
class UStaticMeshComponent;
class UTextRenderComponent;

// Treasure, traps and creatures of the cave dive. Placed (with their meshes) by the level build script.

UCLASS(Abstract)
class WATERBASIC_API ACaveProp : public AActor
{
    GENERATED_BODY()

public:
    ACaveProp();
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cave")
    TObjectPtr<UStaticMeshComponent> Mesh;

protected:
    AVRSwimPawn* Diver() const;
    FVector Head() const;                  // the diver's eyes
    bool LitByTorch(const FVector& Where, float Range) const;
    bool FlareNear(const FVector& Where, float Range) const;
    bool Sees(const FVector& From, const FVector& To) const;   // no rock in between
    void Rumble(float Strength, float Seconds);
    void Say(const FString& Text, const FColor& Color, const FVector& Where, float Seconds);
    void HurtAir(float Seconds, const FString& Cause);

private:
    UPROPERTY(Transient)
    TObjectPtr<UTextRenderComponent> Note;

    float NoteTime = 0.f;
    float RumbleTime = 0.f;
};

UCLASS()
class WATERBASIC_API ACaveTreasure : public ACaveProp
{
    GENERATED_BODY()

public:
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(EditAnywhere, Category = "Cave")
    int32 Points = 100;

    UPROPERTY(EditAnywhere, Category = "Cave")
    FString Label = TEXT("Find");

private:
    bool bTaken = false;
};

UENUM(BlueprintType)
enum class ECaveTrapKind : uint8 { Rockfall, Silt, Snag };

UCLASS()
class WATERBASIC_API ACaveTrap : public ACaveProp
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(EditAnywhere, Category = "Cave")
    ECaveTrapKind Kind = ECaveTrapKind::Rockfall;

private:
    void TickRockfall(float DeltaSeconds);
    void TickSilt(float DeltaSeconds);
    void TickSnag(float DeltaSeconds);

    FVector Floor = FVector::ZeroVector;
    float Timer = 0.f;
    float Speed = 0.f;
    float Struggle = 0.f;
    FVector LastHands[2];
    int32 Stage = 0;       // 0 waiting, 1 sprung, 2 spent
    bool bHit = false;
};

UENUM(BlueprintType)
enum class ECaveCreatureKind : uint8 { Eel, Stalker, Lurker, Boss };

UCLASS()
class WATERBASIC_API ACaveCreature : public ACaveProp
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(EditAnywhere, Category = "Cave")
    ECaveCreatureKind Kind = ECaveCreatureKind::Eel;

    // Awarded for a harpoon kill (set per creature by the level build: deeper means more)
    UPROPERTY(EditAnywhere, Category = "Cave")
    int32 Points = 100;

    // Hits it takes (an eel one, a stalker two)
    UPROPERTY(EditAnywhere, Category = "Cave")
    int32 Health = 1;

    bool CanBeSpeared() const;
    float SpearRadius() const;
    // A harpoon bolt arrives travelling along Direction
    void Spear(const FVector& Direction);

    // Boss only: its name, and how far from its chamber centre it roams
    UPROPERTY(EditAnywhere, Category = "Cave")
    FString BossName = TEXT("Cave boss");

    UPROPERTY(EditAnywhere, Category = "Cave")
    float PatrolRadius = 1500.f;

    // Boss only: how far from its origin a harpoon bolt still hits it, and the bite reach (0.7 of it)
    UPROPERTY(EditAnywhere, Category = "Cave")
    float HitRadius = 300.f;

    // Eel only: points out of its hole in the wall
    UPROPERTY(EditAnywhere, Category = "Cave")
    FVector Out = FVector::ForwardVector;

private:
    void TickEel(float DeltaSeconds, const FVector& Eyes);
    void TickStalker(float DeltaSeconds, const FVector& Eyes);
    void TickLurker(float DeltaSeconds, const FVector& Eyes);
    void TickBoss(float DeltaSeconds, const FVector& Eyes);
    void Face(const FVector& Direction, float DeltaSeconds, float Rate);

    FVector Home = FVector::ZeroVector;
    FVector Velocity = FVector::ZeroVector;
    bool bDead = false;
    int32 State = 0;
    float Timer = 0.f;
    float Lit = 0.f;
    float Age = 0.f;
};

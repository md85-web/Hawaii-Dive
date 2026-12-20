#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "BreathSubsystem.generated.h"

class USwimMovementComponent;

// Breath for the diver. Drains while the head is under water, refills quickly at the surface.
// Running out is gentle: no damage and no failed dive, the diver is carried up toward the surface until
// they can breathe again. Full lungs come from the Lung Capacity upgrade (UProgressionSubsystem).
// Console: Breath.Status, Breath.Fill.
UCLASS()
class WATERBASIC_API UBreathSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    // Seconds of air left, and full lungs
    UFUNCTION(BlueprintPure, Category = "Breath")
    float GetBreathSeconds() const { return Breath; }

    UFUNCTION(BlueprintPure, Category = "Breath")
    float GetMaxBreathSeconds() const;

    // 0 to 1
    UFUNCTION(BlueprintPure, Category = "Breath")
    float GetFraction() const;

    UFUNCTION(BlueprintPure, Category = "Breath")
    bool IsLow() const { return GetFraction() <= LowFraction && bUnderwater; }

    UFUNCTION(BlueprintPure, Category = "Breath")
    bool IsOutOfBreath() const { return bOutOfBreath; }

    // A bite or similar: lose this many seconds of air (never below empty)
    UFUNCTION(BlueprintCallable, Category = "Breath")
    void Drain(float Seconds, const FString& Cause);

    // Seconds since the last Drain, or a large number when none this dive; and what it was
    UFUNCTION(BlueprintPure, Category = "Breath")
    float GetSecondsSinceDrain() const;

    UFUNCTION(BlueprintPure, Category = "Breath")
    FString GetLastDrainText() const { return LastDrainText; }

    // Health, 0 to MaxHealth. Bites and traps take some (on top of the air they cost); a med kit gives it back.
    // At 0 the diver is carried up like running out of air, and health comes back at the surface.
    UFUNCTION(BlueprintPure, Category = "Breath")
    float GetHealth() const { return Health; }

    UFUNCTION(BlueprintPure, Category = "Breath")
    float GetMaxHealth() const { return MaxHealth; }

    UFUNCTION(BlueprintCallable, Category = "Breath")
    void Hurt(float Amount, const FString& Cause);

    UFUNCTION(BlueprintCallable, Category = "Breath")
    void Heal(float Amount) { Health = FMath::Min(MaxHealth, Health + Amount); }

    UFUNCTION(BlueprintCallable, Category = "Breath")
    void Refill() { Breath = GetMaxBreathSeconds(); Health = MaxHealth; bOutOfBreath = false; }

    // Air used per second right now: 1 near the surface, faster the deeper you are in the cave dive
    float GetDrainRate() const { return DrainRate; }

    // Head must be this deep (cm) to count as holding breath
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath", meta = (Units = "cm"))
    float DrainDepthCm = 20.f;

    // Seconds of air regained per second at the surface
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath")
    float RefillRate = 20.f;

    // Below this share of full lungs the display warns
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath")
    float LowFraction = 0.25f;

    // Upward push once out of breath (cm/s^2); gentle by design
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath")
    float AscentAcceleration = 220.f;

    // Text bar for the wrist, e.g. "[#######---]"
    UFUNCTION(BlueprintPure, Category = "Breath")
    FString BuildBar(int32 Width = 10) const;

    void LogStatus() const;

private:
    TWeakObjectPtr<USwimMovementComponent> CachedSwim;
    float Breath = -1.f;      // set on first tick
    float Health = 100.f;
    float MaxHealth = 100.f;
    float DrainRate = 1.f;
    bool bUnderwater = false;
    bool bOutOfBreath = false;
    double LastDrainTime = -1000.0;
    FString LastDrainText;
};

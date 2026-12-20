#include "BreathSubsystem.h"
#include "DiveSubsystem.h"
#include "ProgressionSubsystem.h"
#include "SwimMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

bool UBreathSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UBreathSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UBreathSubsystem, STATGROUP_Tickables);
}

void UBreathSubsystem::Drain(float Seconds, const FString& Cause)
{
    if (Seconds <= 0.f) return;
    if (Breath < 0.f) Breath = GetMaxBreathSeconds();
    Breath = FMath::Max(0.f, Breath - Seconds);
    if (const UWorld* World = GetWorld()) LastDrainTime = World->GetTimeSeconds();
    LastDrainText = FString::Printf(TEXT("%s -%.0f s air"), *Cause, Seconds);
}

void UBreathSubsystem::Hurt(float Amount, const FString& Cause)
{
    if (Amount <= 0.f) return;
    Health = FMath::Max(0.f, Health - Amount);
    if (const UWorld* World = GetWorld()) LastDrainTime = World->GetTimeSeconds();
    LastDrainText = FString::Printf(TEXT("%s -%.0f health"), *Cause, Amount);
    if (Health <= 0.f) bOutOfBreath = true;     // knocked out: carried up toward the surface
}

float UBreathSubsystem::GetSecondsSinceDrain() const
{
    const UWorld* World = GetWorld();
    return World ? static_cast<float>(World->GetTimeSeconds() - LastDrainTime) : 1000.f;
}

float UBreathSubsystem::GetMaxBreathSeconds() const
{
    const UProgressionSubsystem* P = UProgressionSubsystem::Get(this);
    return P ? P->GetMaxBreathSeconds() : 60.f;
}

float UBreathSubsystem::GetFraction() const
{
    const float Max = GetMaxBreathSeconds();
    return Max > 0.f ? FMath::Clamp(Breath / Max, 0.f, 1.f) : 1.f;
}

void UBreathSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    const float Max = GetMaxBreathSeconds();
    if (Breath < 0.f) Breath = Max;
    Breath = FMath::Min(Breath, Max);          // a lower max (e.g. after a reset) never leaves extra air

    const UWorld* World = GetWorld();
    const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn) return;

    USwimMovementComponent* Swim = CachedSwim.Get();
    if (!Swim || Swim->GetOwner() != Pawn)
    {
        Swim = Pawn->FindComponentByClass<USwimMovementComponent>();
        CachedSwim = Swim;
    }
    const UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>();
    if (!Swim || !Dive) return;

    bUnderwater = Swim->IsInWater() && Dive->GetDepthCm() > DrainDepthCm;

    // Cave dive only: pressure makes air go faster with depth (x1.5 at 100 m, x2.5 at 300 m, about x3.7 at 1300 m), so the bottom needs gear
    const FString Map = World->GetMapName();
    DrainRate = Map.Contains(TEXT("Cave")) && !Map.Contains(TEXT("Hub")) ? 1.f + FMath::Min(FMath::Max(0.f, Dive->GetDepthCm()), 30000.f) / 20000.f + FMath::Max(0.f, Dive->GetDepthCm() - 30000.f) / 150000.f : 1.f;

    if (bUnderwater)
    {
        Breath = FMath::Max(0.f, Breath - DeltaTime * DrainRate);
        if (Breath <= 0.f || Health <= 0.f) bOutOfBreath = true;
        if (bOutOfBreath)
        {
            // Carried up, gently. The diver can still steer; this only adds lift.
            Swim->AddStrokeImpulse(FVector(0.f, 0.f, AscentAcceleration * DeltaTime), /*bFromHands=*/false);
        }
    }
    else
    {
        Breath = FMath::Min(Max, Breath + FMath::Max(RefillRate, Max / 8.f) * DeltaTime);   // a full tank refills in 8 s
        // Back to normal once there is a comfortable amount of air again
        Health = FMath::Min(MaxHealth, Health + 12.f * DeltaTime);     // recovered at the surface
        if (bOutOfBreath && Breath >= Max * 0.5f && Health > 0.f) bOutOfBreath = false;
    }
}

FString UBreathSubsystem::BuildBar(int32 Width) const
{
    const int32 Filled = FMath::RoundToInt(GetFraction() * Width);
    FString Out = TEXT("[");
    for (int32 i = 0; i < Width; ++i) Out += (i < Filled) ? TEXT("#") : TEXT("-");
    return Out + TEXT("]");
}

void UBreathSubsystem::LogStatus() const
{
    const FString Line = FString::Printf(TEXT("Breath: %.0f / %.0f s%s"), Breath, GetMaxBreathSeconds(),
                                         bOutOfBreath ? TEXT(" OUT OF BREATH") : TEXT(""));
    UE_LOG(LogTemp, Log, TEXT("%s"), *Line);
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 6.f, FColor::Cyan, Line);
}

namespace
{
    UBreathSubsystem* FindBreath(UWorld* Given)
    {
        if (Given && (Given->WorldType == EWorldType::PIE || Given->WorldType == EWorldType::Game))
            if (UBreathSubsystem* B = Given->GetSubsystem<UBreathSubsystem>()) return B;
        if (GEngine)
            for (const FWorldContext& C : GEngine->GetWorldContexts())
                if (C.World() && (C.WorldType == EWorldType::PIE || C.WorldType == EWorldType::Game))
                    if (UBreathSubsystem* B = C.World()->GetSubsystem<UBreathSubsystem>()) return B;
        return nullptr;
    }
}

static FAutoConsoleCommandWithWorld GBreathStatus(TEXT("Breath.Status"), TEXT("Air left"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (const UBreathSubsystem* B = FindBreath(W)) B->LogStatus(); }));

static FAutoConsoleCommandWithWorld GBreathFill(TEXT("Breath.Fill"), TEXT("Fills the lungs"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (UBreathSubsystem* B = FindBreath(W)) { B->Refill(); B->LogStatus(); } }));

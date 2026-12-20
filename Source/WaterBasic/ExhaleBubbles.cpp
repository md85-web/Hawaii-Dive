#include "ExhaleBubbles.h"
#include "BreathSubsystem.h"
#include "DiveSubsystem.h"
#include "ProgressionSubsystem.h"
#include "SupplyItems.h"
#include "SwimMovementComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

UExhaleBubbles::UExhaleBubbles()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickInterval = 0.03f;   // ~33 Hz is plenty for bubbles, and cheap on Quest
}

void UExhaleBubbles::BeginPlay()
{
    Super::BeginPlay();

    AActor* Owner = GetOwner();
    if (!Owner) return;
    Camera = Owner->FindComponentByClass<UCameraComponent>();
    Swim = Owner->FindComponentByClass<USwimMovementComponent>();
    if (UCameraComponent* Cam = Camera.Get()) LastEye = Cam->GetComponentLocation();

    USceneComponent* Root = Owner->GetRootComponent();
    UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_FlareGlow.M_FlareGlow"));
    if (!Root || !Ball) return;   // no pool, so this component stays silent

    Pool.SetNum(PoolSize);
    Mids.SetNum(PoolSize);
    Bubbles.SetNum(PoolSize);
    for (int32 i = 0; i < PoolSize; ++i)
    {
        // Same recipe as the flare's sparks: a plain sphere, no collision, no shadow, left behind in the water
        UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
        Part->SetupAttachment(Root);
        Part->SetStaticMesh(Ball);
        Part->SetCollisionProfileName(TEXT("NoCollision"));
        Part->SetGenerateOverlapEvents(false);
        Part->SetCastShadow(false);
        Part->SetUsingAbsoluteLocation(true);
        Part->SetUsingAbsoluteRotation(true);
        Part->RegisterComponent();
        Part->SetVisibility(false);
        Owner->AddInstanceComponent(Part);
        Pool[i] = Part;

        if (Glow)
        {
            UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Glow, Part);
            MID->SetVectorParameterValue(TEXT("Color"), BubbleColor);
            Part->SetMaterial(0, MID);
            Mids[i] = MID;
        }
    }
}

int32 UExhaleBubbles::ComputeBubblesPerBurst(bool bHasTank, int32 RebreatherLevel) const
{
    if (!bHasTank) return 0;   // free diving: no air tank, no bubbles

    const int32 Lo = FMath::Clamp(MinBubblesPerBurst, 0, PoolSize);
    const int32 Hi = FMath::Clamp(MaxBubblesPerBurst, Lo, PoolSize);
    const int32 Normal = FMath::RandRange(Lo, Hi);

    float Share = 1.f;
    if (RebreatherLevel == 1) Share = RebreatherOneShare;
    else if (RebreatherLevel >= 2) Share = RebreatherTwoShare;
    if (Share >= 1.f) return Normal;

    // Stochastic rounding: a burst of 4 at 10% is usually 0, sometimes a single tiny puff
    const float Scaled = Normal * Share;
    const int32 Whole = FMath::FloorToInt(Scaled);
    return Whole + (FMath::FRand() < (Scaled - Whole) ? 1 : 0);
}

float UExhaleBubbles::GetBurstIntervalScale(float SwimSpeed) const
{
    // Breath timing: still means longer gaps, hard swimming means shorter ones
    const float Alpha = FMath::Clamp(SwimSpeed / FMath::Max(HardSwimSpeed, 1.f), 0.f, 1.f);
    return FMath::Lerp(StillIntervalScale, HardSwimIntervalScale, Alpha);
}

void UExhaleBubbles::SetBubblesEnabled(bool bOn)
{
    SetComponentTickEnabled(bOn);
    if (!bOn) HideAll();
}

void UExhaleBubbles::HideAll()
{
    for (int32 i = 0; i < Bubbles.Num(); ++i)
    {
        Bubbles[i].Life = 0.f;
        if (Pool.IsValidIndex(i) && Pool[i]) Pool[i]->SetVisibility(false);
    }
    bWasEmitting = false;
}

void UExhaleBubbles::SpawnBubble(const FVector& Mouth)
{
    // Pool full: skip the bubble rather than allocate. Searching from NextSlot spreads the reuse out.
    const int32 N = Bubbles.Num();
    for (int32 k = 0; k < N; ++k)
    {
        const int32 i = (NextSlot + k) % N;
        FBubble& B = Bubbles[i];
        if (B.Life > 0.f) continue;

        B.Pos = Mouth + FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.5f, 0.5f));
        B.Age = 0.f;
        B.Life = FMath::FRandRange(BubbleLifeMin, BubbleLifeMax);
        B.Size = FMath::FRandRange(BubbleSizeMin, BubbleSizeMax);
        B.Rise = FMath::FRandRange(BubbleRiseMin, BubbleRiseMax);
        B.Phase = FMath::FRandRange(0.f, 2.f * PI);
        if (Pool[i]) Pool[i]->SetVisibility(true);
        NextSlot = (i + 1) % N;
        return;
    }
}

void UExhaleBubbles::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    const UCameraComponent* Cam = Camera.Get();
    const UWorld* World = GetWorld();
    if (!Cam || !World || Pool.Num() == 0) return;

    // Eye point and smoothed speed (swim velocity is private, so measure how far the head moves)
    const FVector Eye = Cam->GetComponentLocation();
    if (DeltaTime > KINDA_SMALL_NUMBER)
    {
        const float Raw = FVector::Dist(Eye, LastEye) / DeltaTime;
        Speed = FMath::FInterpTo(Speed, Raw, DeltaTime, 4.f);
    }
    LastEye = Eye;

    // Same underwater test as the breath drain: head in water and deeper than the breath threshold
    const UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>();
    const UBreathSubsystem* Breath = World->GetSubsystem<UBreathSubsystem>();
    const USwimMovementComponent* SwimComp = Swim.Get();
    const UProgressionSubsystem* Prog = UProgressionSubsystem::Get(this);
    const bool bUnderwater = SwimComp && Dive && Breath && SwimComp->IsInWater() && Dive->GetDepthCm() > Breath->DrainDepthCm;

    // Air tank in its slot. No tank means free diving, which means no bubbles
    const bool bTank = Prog && Prog->IsEquipped(SupplyItems::AirTank);
    const bool bEmit = bUnderwater && bTank;

    // Mouth: eye + offset in the head's yaw frame, so pitch and roll don't move the bubbles
    const FVector Mouth = Eye + FRotator(0.f, Cam->GetComponentRotation().Yaw, 0.f).RotateVector(MouthOffset);

    if (bEmit)
    {
        if (!bWasEmitting) BurstTimer = FMath::FRandRange(0.3f, 1.f);   // first breath soon after going under
        BurstTimer -= DeltaTime;
        if (BurstTimer <= 0.f)
        {
            const int32 Count = ComputeBubblesPerBurst(bTank, Prog->GetLevel(EUpgrade::Rebreather));
            for (int32 i = 0; i < Count; ++i) SpawnBubble(Mouth);
            BurstTimer = FMath::FRandRange(BurstIntervalMin, BurstIntervalMax) * GetBurstIntervalScale(Speed);
        }
    }
    bWasEmitting = bEmit;

    // Live bubbles keep rising and fading even after leaving the water, so none are left hanging
    for (int32 i = 0; i < Bubbles.Num(); ++i)
    {
        FBubble& B = Bubbles[i];
        if (B.Life <= 0.f) continue;

        B.Age += DeltaTime;
        if (B.Age >= B.Life)
        {
            B.Life = 0.f;
            if (Pool[i]) Pool[i]->SetVisibility(false);
            continue;
        }

        // Sway: sideways velocity (sin, cos) circles around the path, so the bubble drifts up and doesn't wander off
        const float T = B.Age / B.Life;
        const float Theta = B.Age * WobbleSpeed + B.Phase;
        B.Pos.X += FMath::Sin(Theta) * WobbleSway * DeltaTime;
        B.Pos.Y += FMath::Cos(Theta) * WobbleSway * DeltaTime;
        B.Pos.Z += B.Rise * DeltaTime;

        UStaticMeshComponent* Part = Pool[i];
        if (!Part) continue;
        Part->SetWorldLocation(B.Pos);
        // Shrinks to nothing by its end. The sphere mesh is 100 cm across, so scale = diameter / 100
        Part->SetWorldScale3D(FVector(FMath::Max(B.Size * (1.f - T), 0.01f) / 100.f));
        if (Mids.IsValidIndex(i) && Mids[i]) Mids[i]->SetVectorParameterValue(TEXT("Color"), BubbleColor * (1.f - T));
    }
}

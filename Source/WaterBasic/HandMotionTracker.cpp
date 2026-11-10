#include "HandMotionTracker.h"
#include "Components/SceneComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogHandTracker, Log, All);

UHandMotionTracker::UHandMotionTracker()
{
    PrimaryComponentTick.bCanEverTick = true;
}

void UHandMotionTracker::Initialize(USceneComponent* InTracked, USceneComponent* InOrigin)
{
    Tracked = InTracked;
    Origin = InOrigin;
    Samples.Reset();
    LocalVelocity = FVector::ZeroVector;
    Clock = 0.f;

    // Make sure the controller has updated its transform BEFORE we sample it this frame
    if (InTracked)
    {
        AddTickPrerequisiteComponent(InTracked);
    }
}

FVector UHandMotionTracker::GetWorldVelocity() const
{
    const USceneComponent* O = Origin.Get();
    return O ? O->GetComponentRotation().RotateVector(LocalVelocity) : LocalVelocity;
}

void UHandMotionTracker::TickComponent(float DeltaTime, ELevelTick TickType,
                                       FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    const USceneComponent* T = Tracked.Get();
    const USceneComponent* O = Origin.Get();
    if (!T || !O || DeltaTime <= KINDA_SMALL_NUMBER) return;

    Clock += DeltaTime;

    // Position in the ORIGIN's local space. If the origin moves, this does not change.
    const FVector LocalPos = O->GetComponentTransform().InverseTransformPosition(T->GetComponentLocation());
    Samples.Add({ LocalPos, Clock });

    // Drop samples older than the window, but keep one just outside it as a baseline
    while (Samples.Num() > 2 && (Clock - Samples[1].Time) > SmoothingWindow)
    {
        Samples.RemoveAt(0);
    }

    // v = (p_now - p_prev) / dt for each step, then the mean over the window
    FVector Sum = FVector::ZeroVector;
    int32 Count = 0;
    for (int32 i = 1; i < Samples.Num(); ++i)
    {
        const float Dt = Samples[i].Time - Samples[i - 1].Time;
        if (Dt > KINDA_SMALL_NUMBER)
        {
            Sum += (Samples[i].Position - Samples[i - 1].Position) / Dt;
            ++Count;
        }
    }
    LocalVelocity = Count > 0 ? Sum / Count : FVector::ZeroVector;

    if (bLogPeakSpeed)
    {
        PeakSpeed = FMath::Max(PeakSpeed, LocalVelocity.Size());
        PeakLogTimer += DeltaTime;
        if (PeakLogTimer >= 1.f)
        {
            UE_LOG(LogHandTracker, Log, TEXT("%s peak speed: %.1f cm/s"), *GetName(), PeakSpeed);
            PeakSpeed = 0.f;
            PeakLogTimer = 0.f;
        }
    }
}

#include "StrokeDetector.h"
#include "HandMotionTracker.h"

UStrokeDetector::UStrokeDetector()
{
    PrimaryComponentTick.bCanEverTick = true;
}

void UStrokeDetector::Initialize(UHandMotionTracker* InLeft, UHandMotionTracker* InRight)
{
    Trackers[0] = InLeft;
    Trackers[1] = InRight;

    // Read each tracker's velocity only after it has updated this frame
    if (InLeft)  AddTickPrerequisiteComponent(InLeft);
    if (InRight) AddTickPrerequisiteComponent(InRight);
}

void UStrokeDetector::SetHandGripped(EHandSide Hand, bool bIsGripped)
{
    bGripped[static_cast<int32>(Hand)] = bIsGripped;
}

void UStrokeDetector::SetHandBusy(EHandSide Hand, bool bBusy)
{
    bHandBusy[static_cast<int32>(Hand)] = bBusy;
}

void UStrokeDetector::TickComponent(float DeltaTime, ELevelTick TickType,
                                    FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    for (int32 i = 0; i < 2; ++i)
    {
        ThrustAccel[i] = FVector::ZeroVector;

        const UHandMotionTracker* Tracker = Trackers[i].Get();
        if (!Tracker) continue;

        // Holding the camera: this hand isn't swimming
        if (bHandBusy[i]) continue;

        // Mode gate: grab mode needs the grip held, paddle mode doesn't
        if (Mode == EStrokeMode::GripToGrab && !bGripped[i]) continue;

        FVector HandVel = Tracker->GetWorldVelocity();   // origin-based, so swimming can't feed back
        const float Speed = HandVel.Size();

        if (Speed < MinStrokeSpeed) continue;            // deadzone

        if (Speed > MaxStrokeSpeed)                      // cap
        {
            HandVel *= MaxStrokeSpeed / Speed;
        }

        // Pulling the hand back pushes you forward
        ThrustAccel[i] = -HandVel * StrokeGain;

        const FVector Impulse = ThrustAccel[i] * DeltaTime;   // delta-v this frame (frame-rate independent)
        OnStroke.Broadcast(static_cast<EHandSide>(i), Impulse);
    }
}

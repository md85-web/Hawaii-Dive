#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "StrokeDetector.generated.h"

class UHandMotionTracker;

UENUM(BlueprintType)
enum class EHandSide : uint8
{
    Left,
    Right
};

UENUM(BlueprintType)
enum class EStrokeMode : uint8
{
    GripToGrab,   // only while that hand's grip is held (hold the world, pull it past you)
    OpenPaddle    // any hand movement counts, grip not needed
};

// Impulse = change in velocity (cm/s) to add this frame, in world space
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnStroke, EHandSide, Hand, FVector, Impulse);

UCLASS(ClassGroup = (VR), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UStrokeDetector : public UActorComponent
{
    GENERATED_BODY()

public:
    UStrokeDetector();

    void Initialize(UHandMotionTracker* InLeft, UHandMotionTracker* InRight);

    // The pawn tells us when each grip is pressed or released
    void SetHandGripped(EHandSide Hand, bool bGripped);

    // A hand that is holding something (the photo camera) makes no strokes, in either mode
    void SetHandBusy(EHandSide Hand, bool bBusy);

    // Sum of both hands' thrust acceleration this frame (cm/s^2, world space), for debug drawing
    FVector GetThrustAcceleration() const { return ThrustAccel[0] + ThrustAccel[1]; }

    UPROPERTY(BlueprintAssignable, Category = "Stroke")
    FOnStroke OnStroke;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stroke")
    EStrokeMode Mode = EStrokeMode::GripToGrab;

    // Acceleration per cm/s of hand speed, in 1/s. 3 means a 100 cm/s pull gives 300 cm/s^2.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stroke", meta = (ClampMin = "0.0"))
    float StrokeGain = 3.f;

    // Hand speeds below this (cm/s) are ignored: the deadzone that stops idle waving moving you
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stroke", meta = (ClampMin = "0.0"))
    float MinStrokeSpeed = 30.f;

    // Hand speeds above this (cm/s) are clamped, so a wild flail can't launch you
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stroke", meta = (ClampMin = "0.0"))
    float MaxStrokeSpeed = 300.f;

    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
                               FActorComponentTickFunction* ThisTickFunction) override;

private:
    TWeakObjectPtr<UHandMotionTracker> Trackers[2];
    bool bGripped[2] = { false, false };
    bool bHandBusy[2] = { false, false };
    FVector ThrustAccel[2] = { FVector::ZeroVector, FVector::ZeroVector };
};

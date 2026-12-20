#include "VRComfortComponent.h"
#include "SwimMovementComponent.h"
#include "WaterAtmosphereSettings.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

DEFINE_LOG_CATEGORY_STATIC(LogVRComfort, Log, All);

UVRComfortComponent::UVRComfortComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
}

void UVRComfortComponent::Initialize(USwimMovementComponent* InSwim, UCameraComponent* InCamera, USceneComponent* InOrigin)
{
    Swim = InSwim;
    Camera = InCamera;
    Origin = InOrigin;
}

void UVRComfortComponent::BeginPlay()
{
    Super::BeginPlay();

    CurrentVignette = 0.f;

    // Same MPC as the water atmosphere, from Project Settings > Game > Water Atmosphere,
    // so no level needs a placed sensor
    if (!Collection)
    {
        Collection = GetDefault<UWaterAtmosphereSettings>()->Collection.LoadSynchronous();
    }
    if (!Collection)
    {
        UE_LOG(LogVRComfort, Warning, TEXT("No MPC: set Project Settings > Game > Water Atmosphere > Collection (or assign Collection here). Vignette disabled."));
    }
    PushVignette(0.f);
}

void UVRComfortComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    PushVignette(0.f);
    Super::EndPlay(EndPlayReason);
}

void UVRComfortComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                        FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    const USwimMovementComponent* S = Swim.Get();
    if (!S) return;

    // Any artificial motion counts (swimming, falling, jumping), not only in-water speed
    float Target = 0.f;
    if (bVignetteEnabled)
    {
        const float Range = FMath::Max(S->MaxSwimSpeed - VignetteMinSpeed, 1.f);
        const float Alpha = FMath::Max(FMath::Clamp((S->Velocity.Size() - VignetteMinSpeed) / Range, 0.f, 1.f),
                                       FMath::Clamp(S->GetTurnRate() / 100.f, 0.f, 1.f));
        Target = Alpha * MaxVignette;
    }

    const float Rate = (Target > CurrentVignette) ? VignetteInSpeed : VignetteOutSpeed;
    CurrentVignette = FMath::FInterpTo(CurrentVignette, Target, DeltaTime, Rate);
    PushVignette(CurrentVignette);
}

void UVRComfortComponent::PushVignette(float Value)
{
    UWorld* World = GetWorld();
    if (!Collection || !World) return;

    if (UMaterialParameterCollectionInstance* Inst = World->GetParameterCollectionInstance(Collection))
    {
        if (!Inst->SetScalarParameterValue(VignetteParamName, Value) && !bWarnedMissingParam)
        {
            bWarnedMissingParam = true;
            UE_LOG(LogVRComfort, Warning, TEXT("MPC has no scalar parameter named %s"), *VignetteParamName.ToString());
        }
    }
}

// The player stays where they are; only the heading changes
void UVRComfortComponent::SnapTurn(float Direction)
{
    USceneComponent* O = Origin.Get();
    const UCameraComponent* C = Camera.Get();
    if (!O || !C || FMath::IsNearlyZero(Direction)) return;

    const float Angle = FMath::Sign(Direction) * SnapTurnAngle;
    const FQuat Q(FVector::UpVector, FMath::DegreesToRadians(Angle));

    // Pivot about the head, so the camera's world position doesn't change
    const FVector Pivot = C->GetComponentLocation();
    const FVector NewLocation = Pivot + Q.RotateVector(O->GetComponentLocation() - Pivot);
    O->SetWorldLocationAndRotation(NewLocation, Q * O->GetComponentQuat());
}

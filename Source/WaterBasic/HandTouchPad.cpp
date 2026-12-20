#include "HandTouchPad.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "MotionControllerComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
    TArray<TWeakObjectPtr<UHandTouchPad>> GAllPads;
}

const TArray<TWeakObjectPtr<UHandTouchPad>>& UHandTouchPad::GetAll()
{
    GAllPads.RemoveAll([](const TWeakObjectPtr<UHandTouchPad>& P) { return !P.IsValid(); });
    return GAllPads;
}

void UHandTouchPad::OnRegister()
{
    Super::OnRegister();
    GAllPads.AddUnique(this);
}

void UHandTouchPad::OnUnregister()
{
    GAllPads.Remove(this);
    Super::OnUnregister();
}

bool UHandTouchPad::RayHit(const FVector& Origin, const FVector& Dir, float MaxDist, float& OutDist) const
{
    if (!bEnabled || !IsVisible()) return false;
    const FTransform& T = GetComponentTransform();
    const FVector O = T.InverseTransformPositionNoScale(Origin);
    const FVector D = T.InverseTransformVectorNoScale(Dir);
    if (D.X > -KINDA_SMALL_NUMBER || O.X < -2.f) return false;     // from the front, pointing at the face
    const float t = -O.X / D.X;
    if (t < 0.f || t > MaxDist) return false;
    const FVector P = O + D * t;
    if (FMath::Abs(P.Y) > Extent.Y || FMath::Abs(P.Z) > Extent.Z) return false;
    OutDist = t;
    return true;
}

void UHandTouchPad::PressFromPointer(EControllerHand Hand)
{
    if (!bEnabled) return;
    UWorld* World = GetWorld();
    APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
    if (World && Pawn)
    {
        TWeakObjectPtr<APlayerController> WeakPC(Cast<APlayerController>(Pawn->GetController()));
        if (APlayerController* PC = WeakPC.Get()) PC->SetHapticsByValue(1.f, 1.f, Hand);
        FTimerHandle Unused;
        World->GetTimerManager().SetTimer(Unused, FTimerDelegate::CreateWeakLambda(World, [WeakPC, Hand]()
        {
            if (APlayerController* PC = WeakPC.Get()) PC->SetHapticsByValue(0.f, 0.f, Hand);
        }), 0.12f, false);
    }
    OnPressed.Broadcast(this);      // the owner may destroy us here
}

UHandTouchPad::UHandTouchPad()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = true;
    // After the pawn has moved the controllers this frame
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UHandTouchPad::SetFillBar(UStaticMeshComponent* InFill, float InLeftY, float InFullWidth)
{
    Fill = InFill;
    FillLeftY = InLeftY;
    FillFullWidth = InFullWidth;
    ShownProgress = -1.f;
    UpdateVisuals();
}

void UHandTouchPad::SetLabel(UTextRenderComponent* InLabel, const FString& InIdleText, const FString& InHoldText)
{
    Label = InLabel;
    IdleText = InIdleText;
    HoldText = InHoldText;
    ShownProgress = -1.f;
    UpdateVisuals();
}

void UHandTouchPad::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    if (!bTouchToPress)
    {
        // Laser mode: just show the hover highlight
        Progress = (bHovered && bEnabled) ? 1.f : 0.f;
        UpdateVisuals();
        return;
    }

    // Which controller, if any, is inside the box?
    UMotionControllerComponent* Inside = nullptr;
    APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
    if (bEnabled && Pawn)
    {
        TInlineComponentArray<UMotionControllerComponent*> Hands(Pawn);
        const FTransform& Box = GetComponentTransform();
        for (UMotionControllerComponent* Hand : Hands)
        {
            if (!Hand || !Hand->IsTracked()) continue;
            const FVector Local = Box.InverseTransformPositionNoScale(Hand->GetComponentLocation());
            if (FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y && FMath::Abs(Local.Z) <= Extent.Z)
            {
                Inside = Hand;
                break;
            }
        }
    }

    if (!Inside)
    {
        bLatched = false;
        Progress = 0.f;
        StopHaptics();
        UpdateVisuals();
        return;
    }
    if (bLatched) return;

    const EControllerHand Hand = Inside->GetTrackingMotionSource().ToString().Contains(TEXT("Left"))
        ? EControllerHand::Left : EControllerHand::Right;

    Progress = HoldSeconds > 0.f ? FMath::Min(1.f, Progress + DeltaTime / HoldSeconds) : 1.f;
    if (Progress < 1.f)
    {
        SetHaptics(HapticAmplitude * (0.3f + 0.7f * Progress), Hand);
        UpdateVisuals();
        return;
    }

    // Pressed: one firm buzz, then let the owner react. The owner may destroy us in OnPressed
    // (the menu closing itself), so nothing touches this component after the broadcast.
    bLatched = true;
    UpdateVisuals();
    SetHaptics(1.f, Hand);
    if (UWorld* World = GetWorld())
    {
        TWeakObjectPtr<UHandTouchPad> WeakThis(this);
        TWeakObjectPtr<APlayerController> WeakPC(Cast<APlayerController>(Pawn->GetController()));
        FTimerHandle Unused;
        World->GetTimerManager().SetTimer(Unused, FTimerDelegate::CreateWeakLambda(World, [WeakThis, WeakPC, Hand]()
        {
            if (UHandTouchPad* Pad = WeakThis.Get()) { Pad->StopHaptics(); }
            else if (APlayerController* PC = WeakPC.Get()) { PC->SetHapticsByValue(0.f, 0.f, Hand); }
        }), 0.15f, false);
    }
    OnPressed.Broadcast(this);
}

void UHandTouchPad::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopHaptics();
    Super::EndPlay(EndPlayReason);
}

void UHandTouchPad::SetHaptics(float Amplitude, EControllerHand Hand)
{
    if (HapticAmplitude <= 0.f && Amplitude < 1.f) return;
    APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
    APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (!PC) return;
    if (bHapticsOn && HapticHand != Hand) PC->SetHapticsByValue(0.f, 0.f, HapticHand);
    PC->SetHapticsByValue(1.f, Amplitude, Hand);
    bHapticsOn = true;
    HapticHand = Hand;
}

void UHandTouchPad::StopHaptics()
{
    if (!bHapticsOn) return;
    bHapticsOn = false;
    APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
    if (APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr)
    {
        PC->SetHapticsByValue(0.f, 0.f, HapticHand);
    }
}

void UHandTouchPad::UpdateVisuals()
{
    // Only redraw when the shown value changes in a visible way
    const float Shown = FMath::RoundToFloat(Progress * 50.f) / 50.f;
    if (FMath::IsNearlyEqual(Shown, ShownProgress)) return;
    ShownProgress = Shown;

    if (Fill)
    {
        const bool bShow = Shown > 0.f && bEnabled;
        Fill->SetVisibility(bShow);
        if (bShow)
        {
            const float Width = FMath::Max(0.1f, Shown * FillFullWidth);
            FVector Location = Fill->GetRelativeLocation();
            Location.Y = FillLeftY - Width * 0.5f;
            Fill->SetRelativeLocation(Location);
            FVector Scale = Fill->GetRelativeScale3D();
            Scale.Y = Width / 100.f;       // the engine cube is 100 cm
            Fill->SetRelativeScale3D(Scale);
        }
    }
    if (Label)
    {
        const FString Text = (bTouchToPress && Shown > 0.f && !HoldText.IsEmpty())
            ? FString::Printf(TEXT("%s %d%%"), *HoldText, FMath::RoundToInt(Shown * 100.f))
            : IdleText;
        Label->SetText(FText::FromString(Text));
    }
}

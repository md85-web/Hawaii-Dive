#include "WristGadgets.h"
#include "BreathSubsystem.h"
#include "DiveSubsystem.h"
#include "FishRegistrySubsystem.h"
#include "FishBase.h"
#include "FishSpeciesData.h"
#include "PhotoJournalSubsystem.h"
#include "ProgressionSubsystem.h"
#include "SwimMovementComponent.h"
#include "DiveUIBuild.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "TimerManager.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

// ---------------------------------------------------------------- watch (right wrist)

UWristWatch::UWristWatch()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UWristWatch::BeginPlay()
{
    Super::BeginPlay();

    Text = NewObject<UTextRenderComponent>(GetOwner());
    Text->SetupAttachment(this);
    Text->SetHorizontalAlignment(EHTA_Center);
    Text->SetVerticalAlignment(EVRTA_TextCenter);
    Text->SetWorldSize(TextSize);
    Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Text->SetGenerateOverlapEvents(false);
    Text->SetCastShadow(false);
    Text->RegisterComponent();

    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimer(RefreshTimer, FTimerDelegate::CreateUObject(this, &UWristWatch::Refresh), 0.2f, true);
    }
    Refresh();
}

void UWristWatch::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(RefreshTimer);
    if (Text) { Text->DestroyComponent(); Text = nullptr; }
    Super::EndPlay(EndPlayReason);
}

void UWristWatch::Refresh()
{
    const UWorld* World = GetWorld();
    if (!Text || !World) return;
    const UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>();
    const UBreathSubsystem* Breath = World->GetSubsystem<UBreathSubsystem>();

    FString Out;
    FColor Color(140, 230, 255);
    if (Dive && Dive->GetState() != EDiveState::Ready)
    {
        const float DepthM = Dive->GetDepthCm() / 100.f;
        Out = FString::Printf(TEXT("DEPTH %.1f m\n"), DepthM);
        if (Breath)
        {
            // Time left at this depth (air goes faster deep in the cave)
            const int32 Left = FMath::CeilToInt(Breath->GetBreathSeconds() / Breath->GetDrainRate());
            Out += FString::Printf(TEXT("AIR  %s\n%d:%02d left\n"), *Breath->BuildBar(10), Left / 60, Left % 60);
            if (Breath->GetDrainRate() > 1.05f) Out += FString::Printf(TEXT("using x%.1f\n"), Breath->GetDrainRate());
            // Air to swim straight up at about 1.5 m/s: warn while there is still enough to make it
            const float ToSurface = FMath::Max(0.f, DepthM) / 1.5f * (1.f + FMath::Max(0.f, DepthM) / 200.f);
            if (DepthM > 10.f && Breath->GetDrainRate() > 1.f && Breath->GetBreathSeconds() < ToSurface * 1.3f) { Out += TEXT("TURN BACK\n"); Color = FColor(255, 160, 90); }
            if (Breath->IsLow()) Color = FColor(255, 160, 90);
            if (Breath->IsOutOfBreath()) { Out += TEXT("SURFACE NOW\n"); Color = FColor(255, 90, 70); }
        }
        if (const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this))
        {
            if (Shop->HasScooter())
            {
                if (const AActor* Owner = GetOwner())
                {
                    if (const USwimMovementComponent* Swim = Owner->FindComponentByClass<USwimMovementComponent>())
                    {
                        const int32 Filled = FMath::RoundToInt(Swim->GetScooterFraction() * 10.f);
                        FString Bar = TEXT("[");
                        for (int32 b = 0; b < 10; ++b) Bar += (b < Filled) ? TEXT("#") : TEXT("-");
                        Out += FString::Printf(TEXT("SCOOT %s]%s\n"), *Bar, Swim->IsScooterActive() ? TEXT(" ON") : TEXT(""));
                    }
                }
            }
        }
        if (const UFishRegistrySubsystem* Registry = World->GetSubsystem<UFishRegistrySubsystem>())
        {
            if (Registry->HasRecentThreat())
            {
                Out = FString::Printf(TEXT("!! %s !!\n"), *Registry->GetThreatName()) + Out;
                Color = FColor(255, 90, 70);
            }
        }
        if (Breath && Breath->GetSecondsSinceDrain() < 4.f)
        {
            Out += Breath->GetLastDrainText();
            Color = FColor(255, 90, 70);
        }
    }
    else
    {
        const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
        Out = FString::Printf(TEXT("SURFACE\n%d points"), Shop ? Shop->GetBalance() : 0);
    }
    Text->SetText(FText::FromString(Out.TrimEnd()));
    Text->SetTextRenderColor(Color);
}

// ---------------------------------------------------------------- compass (left wrist)

UWristCompass::UWristCompass()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickInterval = 0.03f;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (CubeAsset.Succeeded()) CubeMesh = CubeAsset.Object;
    if (ShapeMat.Succeeded()) ColorMaterial = ShapeMat.Object;
}

void UWristCompass::BeginPlay()
{
    Super::BeginPlay();
    Build();
    SetShown(false);
}

void UWristCompass::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    for (USceneComponent* C : { (USceneComponent*)Pivot.Get(), (USceneComponent*)Shaft.Get(), (USceneComponent*)Head.Get(),
                                (USceneComponent*)Dial.Get(), (USceneComponent*)Label.Get() })
    {
        if (C) C->DestroyComponent();
    }
    Super::EndPlay(EndPlayReason);
}

void UWristCompass::Build()
{
    AActor* Owner = GetOwner();
    if (!Owner || !CubeMesh) return;

    // Dial: a flat dark disc stand-in (thin box) with the arrow over it. Local X faces the eyes, Y/Z lie in the dial.
    Dial = DiveUI::MakeBox(Owner, this, CubeMesh, ColorMaterial, FVector(-0.4f, 0.f, 0.f), FVector(0.6f, 5.2f, 5.2f), FLinearColor(0.01f, 0.03f, 0.05f));

    Pivot = NewObject<USceneComponent>(Owner);
    Pivot->SetupAttachment(this);
    Pivot->SetRelativeLocation(FVector(0.2f, 0.f, 0.f));
    Pivot->RegisterComponent();

    // Arrow along local +Z of the pivot: a shaft and a wide head
    Shaft = DiveUI::MakeBox(Owner, Pivot, CubeMesh, ColorMaterial, FVector(0.3f, 0.f, 0.6f), FVector(0.5f, 0.55f, 2.4f), FLinearColor(1.f, 0.75f, 0.1f));
    Head  = DiveUI::MakeBox(Owner, Pivot, CubeMesh, ColorMaterial, FVector(0.3f, 0.f, 2.0f), FVector(0.5f, 1.5f, 0.9f), FLinearColor(1.f, 0.35f, 0.1f));

    Label = DiveUI::MakeText(Owner, this, TEXT(""), FVector(0.6f, 0.f, -3.0f), 1.0f, FColor(255, 210, 120));
}

void UWristCompass::SetShown(bool bShow)
{
    bShown = bShow;
    for (USceneComponent* C : { (USceneComponent*)Pivot.Get(), (USceneComponent*)Shaft.Get(), (USceneComponent*)Head.Get(),
                                (USceneComponent*)Dial.Get(), (USceneComponent*)Label.Get() })
    {
        if (C) C->SetVisibility(bShow, true);
    }
}

void UWristCompass::FindTarget()
{
    Target.Reset();
    TargetName.Reset();
    bHasTarget = false;

    const UWorld* World = GetWorld();
    const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    const UPhotoJournalSubsystem* Journal = UPhotoJournalSubsystem::Get(this);
    const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
    if (!Registry || !Journal || !Shop) return;

    const float Range = Shop->GetCompassRangeCm();
    const float RangeSq = Range < 0.f ? TNumericLimits<float>::Max() : Range * Range;
    const FVector Me = GetComponentLocation();

    TArray<AFishBase*> All;
    Registry->GetAllFish(All);
    float Best = RangeSq;
    for (AFishBase* F : All)
    {
        const UFishSpeciesData* S = F->GetSpecies();
        if (!S || Journal->IsDiscovered(S)) continue;
        const float D = FVector::DistSquared(F->GetActorLocation(), Me);
        if (D < Best)
        {
            Best = D;
            Target = F;
            TargetName = Shop->CompassShowsName() ? S->GetLabel() : FString(TEXT("unknown fish"));
            bHasTarget = true;
        }
    }
}

void UWristCompass::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
    const bool bOwned = Shop && Shop->HasCompass();
    if (bOwned != bShown) SetShown(bOwned);
    if (!bOwned || !Pivot) return;

    SearchTimer -= DeltaTime;
    if (SearchTimer <= 0.f || (bHasTarget && !Target.IsValid()))
    {
        SearchTimer = 0.4f;
        FindTarget();
    }

    if (!bHasTarget || !Target.IsValid())
    {
        if (Label)
        {
            const UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this);
            const bool bAllFound = J && J->GetDiscoveredCount() >= const_cast<UPhotoJournalSubsystem*>(J)->GetSpeciesTotal();
            Label->SetText(FText::FromString(bAllFound ? TEXT("all species found") : TEXT("nothing in range")));
        }
        if (Shaft) Shaft->SetVisibility(false);
        if (Head) Head->SetVisibility(false);
        return;
    }
    if (Shaft) Shaft->SetVisibility(true);
    if (Head) Head->SetVisibility(true);

    // Direction to the fish in the dial's own frame: arrow points where it is, shrinking when the fish is straight toward or away from you
    const FVector ToFish = Target->GetActorLocation() - GetComponentLocation();
    const float Dist = ToFish.Size();
    const FVector Local = GetComponentTransform().InverseTransformVectorNoScale(ToFish / FMath::Max(Dist, 1.f));
    const float Target_Angle = FMath::Atan2(-Local.Y, Local.Z);
    Angle = FMath::UnwindRadians(Angle + FMath::UnwindRadians(Target_Angle - Angle) * FMath::Min(1.f, DeltaTime * 14.f));
    Pivot->SetRelativeRotation(FQuat(FVector::XAxisVector, Angle));
    const float InPlane = FMath::Clamp(FMath::Sqrt(Local.Y * Local.Y + Local.Z * Local.Z), 0.35f, 1.f);
    Pivot->SetRelativeScale3D(FVector(1.f, 1.f, InPlane));

    if (Label)
    {
        Label->SetText(FText::FromString(FString::Printf(TEXT("%s\n%d m"), *TargetName, FMath::RoundToInt(Dist / 100.f))));
    }
}

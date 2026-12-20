#include "DiveWatch.h"
#include "BreathSubsystem.h"
#include "DiveSubsystem.h"
#include "DiveUIBuild.h"
#include "FishBase.h"
#include "FishRegistrySubsystem.h"
#include "FishSpeciesData.h"
#include "PhotoJournalSubsystem.h"
#include "ProgressionSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    // The gloves: near-black navy with a cyan accent band
    const FLinearColor GloveNavy(0.004f, 0.008f, 0.05f);
    const FLinearColor GloveCyan(0.f, 0.5f, 0.8f);

    // Where the screen text sits in front of the face (cm)
    constexpr float TextX = 0.8f;

    constexpr TCHAR FaceMaterialPath[] = TEXT("/Game/Materials/M_WatchFace.M_WatchFace");
}

UDiveWatch::UDiveWatch()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickInterval = 0.02f;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderAsset(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneAsset(TEXT("/Engine/BasicShapes/Plane.Plane"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (CubeAsset.Succeeded()) CubeMesh = CubeAsset.Object;
    if (CylinderAsset.Succeeded()) CylinderMesh = CylinderAsset.Object;
    if (PlaneAsset.Succeeded()) PlaneMesh = PlaneAsset.Object;
    if (ShapeMat.Succeeded()) ColorMaterial = ShapeMat.Object;
}

// ---------------------------------------------------------------- building

UStaticMeshComponent* UDiveWatch::MakePart(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Location,
                                           const FRotator& Rotation, const FVector& Scale, const FLinearColor& Color)
{
    AActor* Owner = GetOwner();
    UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
    C->SetupAttachment(this);
    C->SetStaticMesh(Mesh);
    C->SetRelativeLocationAndRotation(Location, Rotation);
    C->SetRelativeScale3D(Scale);
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetGenerateOverlapEvents(false);
    C->SetCastShadow(false);
    C->SetCanEverAffectNavigation(false);
    if (Material)
    {
        UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Material, C);
        MID->SetVectorParameterValue(TEXT("Color"), Color);
        C->SetMaterial(0, MID);
    }
    C->RegisterComponent();
    Parts.Add(C);
    return C;
}

UTextRenderComponent* UDiveWatch::MakeLabel(const FVector& Location, float Size, const FColor& Color)
{
    UTextRenderComponent* T = NewObject<UTextRenderComponent>(GetOwner(), NAME_None, RF_Transient);
    T->SetupAttachment(this);
    T->SetRelativeLocation(Location);
    T->SetHorizontalAlignment(EHTA_Center);
    T->SetVerticalAlignment(EVRTA_TextCenter);
    T->SetWorldSize(Size);
    T->SetTextRenderColor(Color);
    T->SetText(FText::GetEmpty());
    T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    T->SetGenerateOverlapEvents(false);
    T->SetCastShadow(false);
    T->SetVisibility(false);
    T->RegisterComponent();
    Parts.Add(T);
    return T;
}

void UDiveWatch::Build()
{
    if (!GetOwner() || !CubeMesh || !CylinderMesh || !PlaneMesh) return;
    const float R = FaceRadiusCm;

    // Strap plate under the case, running along the arm (the arm is the dial's Y axis), with a cyan stripe along each edge
    MakePart(CubeMesh, ColorMaterial, FVector(-1.0f, 0.f, 0.f), FRotator::ZeroRotator, FVector(1.0f, 11.f, R * 1.45f) / 100.f, GloveNavy);
    for (const float Side : { -1.f, 1.f })
    {
        MakePart(CubeMesh, ColorMaterial, FVector(-0.95f, 0.f, Side * R * 0.70f), FRotator::ZeroRotator, FVector(1.0f, 11.f, 0.35f) / 100.f, GloveCyan);
    }

    // Case: a cyan rim under a navy bezel. The engine cylinder stands along Z, so pitch it to point along X.
    MakePart(CylinderMesh, ColorMaterial, FVector(-0.15f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector((R + 0.95f) * 2.f, (R + 0.95f) * 2.f, 0.5f) / 100.f, GloveCyan);
    MakePart(CylinderMesh, ColorMaterial, FVector(0.f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector((R + 0.55f) * 2.f, (R + 0.55f) * 2.f, 1.2f) / 100.f, GloveNavy);

    // Crown at the 3 o'clock edge (toward the fingers): the cyan button that changes mode
    MakePart(CylinderMesh, ColorMaterial, FVector(0.f, -(R + 0.9f), 0.f), FRotator(0.f, 0.f, 90.f), FVector(1.7f, 1.7f, 1.4f) / 100.f, GloveCyan);

    // Face: one flat plane facing +X with the unlit watch material (rings, mode dots, fish arrow)
    UMaterialInterface* FaceMaterial = LoadObject<UMaterialInterface>(nullptr, FaceMaterialPath);
    Face = MakePart(PlaneMesh, nullptr, FVector(0.62f, 0.f, 0.f), FRotator(-90.f, 0.f, 0.f), FVector(R * 2.f / 100.f, R * 2.f / 100.f, 1.f), GloveNavy);
    if (FaceMaterial)
    {
        FaceMID = UMaterialInstanceDynamic::Create(FaceMaterial, this);
        Face->SetMaterial(0, FaceMID);
    }
    else
    {
        // Without the material the watch still shows its numbers on a plain dark face
        UE_LOG(LogTemp, Warning, TEXT("DiveWatch: %s not found, drawing a plain face"), FaceMaterialPath);
        UMaterialInstanceDynamic* Plain = ColorMaterial ? UMaterialInstanceDynamic::Create(ColorMaterial, this) : nullptr;
        if (Plain) { Plain->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.01f, 0.02f, 0.05f)); Face->SetMaterial(0, Plain); }
    }

    // Screen text, centred on the face (Y = 0), stacked by Z
    SignText    = MakeLabel(FVector(TextX, 0.f, 1.6f), 0.9f, FColor(70, 160, 190));
    TopText     = MakeLabel(FVector(TextX, 0.f, 1.6f), 0.45f, FColor(70, 160, 190));
    ValueText   = MakeLabel(FVector(TextX, 0.f, 0.3f), 1.2f, FColor(140, 230, 255));
    CaptionText = MakeLabel(FVector(TextX, 0.f, -1.1f), 0.45f, FColor(140, 230, 255));
}

void UDiveWatch::DestroyParts()
{
    for (UActorComponent* C : Parts)
    {
        if (C) C->DestroyComponent();
    }
    Parts.Reset();
    Face = nullptr; FaceMID = nullptr; SignText = nullptr; ValueText = nullptr; CaptionText = nullptr; TopText = nullptr;
}

void UDiveWatch::BeginPlay()
{
    Super::BeginPlay();
    Build();
    bFaceDirty = true;
    Refresh();
}

void UDiveWatch::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PulseTimer);
    DestroyParts();
    Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------- modes and fish

void UDiveWatch::NextMode()
{
    Mode = static_cast<EWatchMode>((static_cast<uint8>(Mode) + 1) % 3);
    if (Mode == EWatchMode::FishFinder)
    {
        bManualTarget = false;
        PickTarget(false);
        SearchTimer = 0.5f;
    }
    bFaceDirty = true;
    Refresh();
}

void UDiveWatch::NextFish()
{
    PickTarget(true);
    SearchTimer = 0.5f;
    Refresh();
}

void UDiveWatch::PickTarget(bool bAdvance)
{
    bHasTarget = false;
    const UWorld* World = GetWorld();
    const UFishRegistrySubsystem* Registry = World ? World->GetSubsystem<UFishRegistrySubsystem>() : nullptr;
    const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
    if (!Registry || !Shop || !Shop->HasCompass())
    {
        Target.Reset();
        return;
    }

    const float Range = Shop->GetCompassRangeCm();
    const float RangeSq = Range < 0.f ? TNumericLimits<float>::Max() : Range * Range;
    const FVector Me = GetComponentLocation();

    struct FCandidate { AFishBase* Fish; float DistSq; };
    TArray<AFishBase*> All;
    Registry->GetAllFish(All);
    TArray<FCandidate> Candidates;
    Candidates.Reserve(All.Num());
    for (AFishBase* F : All)
    {
        if (!IsValid(F)) continue;
        const float D = FVector::DistSquared(F->GetActorLocation(), Me);
        if (D <= RangeSq) Candidates.Add({ F, D });
    }
    if (Candidates.Num() == 0)
    {
        Target.Reset();
        bManualTarget = false;
        return;
    }
    Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.DistSq < B.DistSq; });

    const AFishBase* Current = Target.Get();
    const int32 CurrentIndex = Candidates.IndexOfByPredicate([Current](const FCandidate& C) { return C.Fish == Current; });

    int32 Pick = 0;
    if (bAdvance)
    {
        Pick = CurrentIndex == INDEX_NONE ? 0 : (CurrentIndex + 1) % Candidates.Num();
        bManualTarget = Candidates.Num() > 1;   // the player chose; stay on it until it leaves range
    }
    else if (bManualTarget)
    {
        if (CurrentIndex != INDEX_NONE) Pick = CurrentIndex;
        else bManualTarget = false;              // lost it: back to following the nearest
    }

    AFishBase* Chosen = Candidates[Pick].Fish;
    Target = Chosen;
    bHasTarget = true;

    const UFishSpeciesData* Species = Chosen->GetSpecies();
    const bool bNames = Shop->CompassShowsName();
    TargetName = (bNames && Species) ? Species->GetLabel() : FString(TEXT("fish"));
    const UPhotoJournalSubsystem* Journal = UPhotoJournalSubsystem::Get(this);
    bTargetNew = bNames && Species && Journal && !Journal->IsDiscovered(Species);
}

void UDiveWatch::RefreshFish(float Dt)
{
    const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
    const bool bActive = Mode == EWatchMode::FishFinder && Shop && Shop->HasCompass();
    if (!bActive)
    {
        if (ArrowOn != 0.f) { ArrowOn = 0.f; bFaceDirty = true; }
        return;
    }

    SearchTimer -= Dt;
    if (SearchTimer <= 0.f || (bHasTarget && !Target.IsValid()))
    {
        SearchTimer = 0.5f;
        PickTarget(false);
    }

    if (!bHasTarget || !Target.IsValid())
    {
        if (ArrowOn != 0.f) { ArrowOn = 0.f; bFaceDirty = true; }
        return;
    }

    // Direction to the fish in the dial's own frame. The arrow points where the fish is across the dial and shrinks
    // when the fish is straight toward or away from the viewer.
    const FVector ToFish = Target->GetActorLocation() - GetComponentLocation();
    const float Dist = ToFish.Size();
    TargetDistCm = Dist;
    const FVector Local = GetComponentTransform().InverseTransformVectorNoScale(ToFish / FMath::Max(Dist, 1.f));
    const float Wanted = FMath::Atan2(-Local.Y, Local.Z);
    Angle = FMath::UnwindRadians(Angle + FMath::UnwindRadians(Wanted - Angle) * FMath::Min(1.f, Dt * 14.f));
    ArrowAngle = Angle;
    ArrowScale = FMath::Clamp(FMath::Sqrt(Local.Y * Local.Y + Local.Z * Local.Z), 0.35f, 1.f);
    ArrowOn = 1.f;
    bFaceDirty = true;
}

// ---------------------------------------------------------------- text and rings

void UDiveWatch::ShowAlert(const FString& Text, const FColor& Color, float Seconds)
{
    const UWorld* World = GetWorld();
    AlertText = Text;
    AlertColor = Color;
    AlertUntil = World ? World->GetTimeSeconds() + Seconds : 0.0;
    Refresh();
}

bool UDiveWatch::BuildAlert(FString& OutText, FColor& OutColor) const
{
    const UWorld* World = GetWorld();
    if (!World) return false;
    const UBreathSubsystem* Breath = World->GetSubsystem<UBreathSubsystem>();
    const UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>();

    if (const UFishRegistrySubsystem* Registry = World->GetSubsystem<UFishRegistrySubsystem>())
    {
        if (Registry->HasRecentThreat())
        {
            OutText = FString::Printf(TEXT("!! %s !!"), *Registry->GetThreatName());
            OutColor = FColor(255, 90, 70);
            return true;
        }
    }
    if (Breath && Breath->IsOutOfBreath())
    {
        OutText = TEXT("SURFACE NOW");
        OutColor = FColor(255, 90, 70);
        return true;
    }
    if (Breath && Breath->GetSecondsSinceDrain() < 4.f)
    {
        OutText = Breath->GetLastDrainText();
        OutColor = FColor(255, 90, 70);
        return true;
    }
    if (Breath && Dive && Dive->GetState() != EDiveState::Ready)
    {
        // Air to swim straight up at about 1.5 m/s: warn while there is still enough to make it
        const float DepthM = FMath::Max(0.f, Dive->GetDepthCm() / 100.f);
        const float ToSurface = DepthM / 1.5f * (1.f + DepthM / 200.f);
        if (DepthM > 10.f && Breath->GetDrainRate() > 1.f && Breath->GetBreathSeconds() < ToSurface * 1.3f)
        {
            OutText = TEXT("TURN BACK");
            OutColor = FColor(255, 160, 90);
            return true;
        }
    }
    if (!AlertText.IsEmpty() && World->GetTimeSeconds() < AlertUntil)
    {
        OutText = AlertText;
        OutColor = AlertColor;
        return true;
    }
    return false;
}

void UDiveWatch::SetText(UTextRenderComponent* T, const FString& S, const FColor& C, float Size, float Z)
{
    if (!T) return;
    if (S.IsEmpty())
    {
        T->SetVisibility(false);
        return;
    }
    if (T->Text.ToString() != S) T->SetText(FText::FromString(S));
    T->SetTextRenderColor(C);
    T->SetWorldSize(Size);
    T->SetRelativeLocation(FVector(TextX, 0.f, Z));
    T->SetVisibility(true);
}

void UDiveWatch::Refresh()
{
    const UWorld* World = GetWorld();
    if (!World || !ValueText) return;
    const UDiveSubsystem* Dive = World->GetSubsystem<UDiveSubsystem>();
    const UBreathSubsystem* Breath = World->GetSubsystem<UBreathSubsystem>();
    const UProgressionSubsystem* Shop = UProgressionSubsystem::Get(this);
    const bool bDiving = Dive && Dive->GetState() != EDiveState::Ready;

    // Rings: health outside, air inside. Amber, then red, as they run low.
    if (Breath)
    {
        HealthFrac = FMath::Clamp(Breath->GetHealth() / FMath::Max(1.f, Breath->GetMaxHealth()), 0.f, 1.f);
        AirFrac = FMath::Clamp(Breath->GetFraction(), 0.f, 1.f);
    }
    else
    {
        HealthFrac = AirFrac = 1.f;
    }
    HealthColor = HealthFrac > 0.5f ? FLinearColor(0.1f, 0.85f, 0.35f) : (HealthFrac > 0.25f ? FLinearColor(1.f, 0.65f, 0.1f) : FLinearColor(1.f, 0.15f, 0.1f));
    AirColor = AirFrac > 0.35f ? FLinearColor(0.f, 0.65f, 0.95f) : (AirFrac > 0.15f ? FLinearColor(1.f, 0.65f, 0.1f) : FLinearColor(1.f, 0.15f, 0.1f));
    bHealthLow = HealthFrac <= 0.25f;
    bAirLow = AirFrac <= 0.15f || (Breath && Breath->IsLow());
    bFaceDirty = true;

    const FColor Cyan(140, 230, 255);
    const FColor Dim(70, 160, 190);
    FString Sign, Top, Value, Cap;
    FColor ValueColor = Cyan, CapColor = Dim;
    float ValueSize = 1.2f, ValueZ = 0.3f;

    switch (Mode)
    {
    case EWatchMode::Money:
    {
        // A subtle $ above the number of points the player has
        Sign = TEXT("$");
        Value = FText::AsNumber(Shop ? Shop->GetBalance() : 0).ToString();
        if (bDiving && Dive && Dive->GetDiveScore() > 0) Cap = FString::Printf(TEXT("+%d this dive"), Dive->GetDiveScore());
        break;
    }
    case EWatchMode::Surface:
    {
        // Depth is the distance to the surface
        const float DepthM = bDiving && Dive ? FMath::Max(0.f, Dive->GetDepthCm() / 100.f) : 0.f;
        Top = TEXT("SURFACE");
        Value = DepthM < 100.f ? FString::Printf(TEXT("%.1f m"), DepthM) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(DepthM));
        if (bDiving && Dive)
        {
            const int32 Secs = FMath::FloorToInt(Dive->GetDiveSeconds());
            Cap = FString::Printf(TEXT("dive %d:%02d"), Secs / 60, Secs % 60);
        }
        break;
    }
    case EWatchMode::FishFinder:
    default:
    {
        if (!Shop || !Shop->HasCompass())
        {
            Value = TEXT("LOCKED");
            ValueSize = 0.75f;
            ValueColor = FColor(255, 170, 90);
            Cap = TEXT("buy Fish Compass");
        }
        else if (!bHasTarget || !Target.IsValid())
        {
            Value = TEXT("NO FISH");
            ValueSize = 0.7f;
            Cap = TEXT("in range");
        }
        else
        {
            // The arrow is drawn by the face material; distance above it, name below
            const int32 M = FMath::RoundToInt(TargetDistCm / 100.f);
            Top = FString::Printf(TEXT("%d m"), M);
            Cap = TargetName.Left(14) + (bTargetNew ? TEXT("\nNEW") : TEXT(""));
            if (bTargetNew) CapColor = FColor(255, 215, 120);
            ValueSize = 0.f;
        }
        break;
    }
    }

    // Warnings and photo results take the caption line in any mode
    FString AlertStr;
    FColor AlertCol;
    if (BuildAlert(AlertStr, AlertCol))
    {
        Cap = AlertStr;
        CapColor = AlertCol;
    }

    // Wrap the caption to two short lines so it stays inside the round screen
    if (Cap.Contains(TEXT("\n")) == false && Cap.Len() > 13) Cap = DiveUI::Wrap(Cap, 13);
    TArray<FString> Lines;
    Cap.ParseIntoArray(Lines, TEXT("\n"), true);
    if (Lines.Num() > 2) Cap = Lines[0] + TEXT("\n") + Lines[1];

    // Number size shrinks with its length so it never leaves the screen
    if (ValueSize > 0.f && Mode != EWatchMode::FishFinder)
    {
        ValueSize = FMath::Clamp(3.9f / (FMath::Max(1, Value.Len()) * 0.64f), 0.7f, 1.35f);
    }

    SetText(SignText, Sign, Dim, 0.9f, 1.55f);
    SetText(TopText, Top, Mode == EWatchMode::FishFinder ? Cyan : Dim, Mode == EWatchMode::FishFinder ? 0.8f : 0.45f, Mode == EWatchMode::FishFinder ? 1.65f : 1.6f);
    SetText(ValueText, ValueSize > 0.f ? Value : FString(), ValueColor, ValueSize, ValueZ);
    SetText(CaptionText, Cap, CapColor, 0.45f, -1.1f);
}

void UDiveWatch::ApplyFaceParams()
{
    if (!FaceMID) return;
    FaceMID->SetScalarParameterValue(TEXT("Health"), HealthFrac);
    FaceMID->SetScalarParameterValue(TEXT("Air"), AirFrac);
    FaceMID->SetScalarParameterValue(TEXT("HealthGlow"), HealthGlow);
    FaceMID->SetScalarParameterValue(TEXT("AirGlow"), AirGlow);
    FaceMID->SetScalarParameterValue(TEXT("Mode"), static_cast<float>(static_cast<uint8>(Mode)));
    FaceMID->SetScalarParameterValue(TEXT("ArrowOn"), ArrowOn);
    FaceMID->SetScalarParameterValue(TEXT("ArrowAngle"), ArrowAngle);
    FaceMID->SetScalarParameterValue(TEXT("ArrowScale"), ArrowScale);
    FaceMID->SetVectorParameterValue(TEXT("HealthColor"), HealthColor);
    FaceMID->SetVectorParameterValue(TEXT("AirColor"), AirColor);
}

// ---------------------------------------------------------------- touch

void UDiveWatch::FeedFinger(const FVector& InTipWorld, bool bInHandFree)
{
    TipWorld = InTipWorld;
    bHandFree = bInHandFree;
    bHaveTip = true;
}

void UDiveWatch::Pulse()
{
    const APawn* Pawn = Cast<APawn>(GetOwner());
    APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    UWorld* World = GetWorld();
    if (!PC || !World) return;
    PC->SetHapticsByValue(1.f, 0.5f, EControllerHand::Right);
    World->GetTimerManager().SetTimer(PulseTimer, FTimerDelegate::CreateWeakLambda(this, [PCWeak = TWeakObjectPtr<APlayerController>(PC)]()
    {
        if (APlayerController* P = PCWeak.Get()) P->SetHapticsByValue(0.f, 0.f, EControllerHand::Right);
    }), 0.07f, false);
}

void UDiveWatch::Press(bool bCrown)
{
    // The crown always changes mode. The face picks the next fish in fish finder mode, and changes mode otherwise.
    if (bCrown || Mode != EWatchMode::FishFinder) NextMode();
    else NextFish();
    Pulse();
}

void UDiveWatch::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    const UWorld* World = GetWorld();
    if (!World) return;

    // Text and rings at 10 Hz
    RefreshTimer -= DeltaTime;
    if (RefreshTimer <= 0.f)
    {
        RefreshTimer = 0.1f;
        Refresh();
    }

    // The fish arrow every frame, so it follows the wrist smoothly
    RefreshFish(DeltaTime);

    // Low-air and low-health rings pulse
    const float Pulse01 = 0.65f + 0.35f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 8.f);
    const float NewAirGlow = bAirLow ? Pulse01 : 1.f;
    const float NewHealthGlow = bHealthLow ? Pulse01 : 1.f;
    if (!FMath::IsNearlyEqual(NewAirGlow, AirGlow, 0.01f) || !FMath::IsNearlyEqual(NewHealthGlow, HealthGlow, 0.01f))
    {
        AirGlow = NewAirGlow;
        HealthGlow = NewHealthGlow;
        bFaceDirty = true;
    }
    if (bFaceDirty)
    {
        bFaceDirty = false;
        ApplyFaceParams();
    }

    // Fingertip of the other hand: press when it arrives at the crown or the glass, once until it leaves
    PressCooldown = FMath::Max(0.f, PressCooldown - DeltaTime);
    if (bHaveTip && bHandFree)
    {
        const FVector L = GetComponentTransform().InverseTransformPosition(TipWorld);
        const bool bDepthOk = L.X >= TouchDepthRange.X && L.X <= TouchDepthRange.Y;
        const FVector2D OnDial(L.Y, L.Z);
        const bool bCrown = bDepthOk && FVector2D::Distance(OnDial, FVector2D(-(FaceRadiusCm + 0.9f), 0.f)) <= CrownTouchRadius;
        const bool bFace = bDepthOk && OnDial.Size() <= FaceTouchRadius;
        const bool bInside = bCrown || bFace;
        if (bInside && !bTipInside && PressCooldown <= 0.f)
        {
            Press(bCrown);
            PressCooldown = 0.4f;
        }
        bTipInside = bInside;
    }
    else
    {
        bTipInside = false;
    }
    bHaveTip = false;   // the pawn feeds a fresh position every frame
}

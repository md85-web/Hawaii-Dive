#include "DiveGear.h"
#include "BreathSubsystem.h"
#include "CaveTools.h"
#include "DiveSiteBoard.h"
#include "ProgressionSubsystem.h"
#include "SupplyItems.h"
#include "SupplyShop.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "TimerManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"

// ---------------- hand item ----------------
AHandItem::AHandItem()
{
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);
}

UStaticMeshComponent* AHandItem::AddPart(const TCHAR* Name, const TCHAR* MeshPath, const FVector& Location,
                                         const FRotator& Rotation, const FVector& Scale)
{
    UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
    Part->SetupAttachment(Root);
    Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, MeshPath));
    Part->SetRelativeLocation(Location);
    Part->SetRelativeRotation(Rotation);
    Part->SetRelativeScale3D(Scale);
    Part->SetCollisionProfileName(TEXT("NoCollision"));
    Part->SetCastShadow(false);
    return Part;
}

UMaterialInterface* AHandItem::ToolMaterial()
{
    // Self-lit (it shades itself), so a tool keeps its colour in the dark cave where the engine's lit shape material goes black
    UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_ToolShade.M_ToolShade"));
    return M ? M : LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
}

FLinearColor AHandItem::TierColor(int32 Tier, int32 MaxTier)
{
    static const FLinearColor Ramp[3] = { FLinearColor(0.95f, 0.62f, 0.02f), FLinearColor(0.05f, 0.32f, 1.f), FLinearColor(0.6f, 0.1f, 1.f) };
    const float F = MaxTier > 0 ? FMath::Clamp(static_cast<float>(Tier) / MaxTier, 0.f, 1.f) : 0.f;
    const float X = F * 2.f;
    const int32 I = FMath::Min(FMath::FloorToInt(X), 1);
    return FMath::Lerp(Ramp[I], Ramp[I + 1], X - I);
}

bool AHandItem::UseToolMesh(const TCHAR* MeshPath, const FLinearColor& Tier, const FVector& Offset, const FRotator& Rot, const FVector& Scale)
{
    UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
    if (!Mesh) return false;
    if (!ToolMesh)
    {
        ToolMesh = NewObject<UStaticMeshComponent>(this);
        ToolMesh->SetupAttachment(Root);
        ToolMesh->SetCollisionProfileName(TEXT("NoCollision"));
        ToolMesh->SetCastShadow(false);
        ToolMesh->RegisterComponent();
    }
    ToolMesh->SetStaticMesh(Mesh);
    ToolMesh->SetRelativeLocationAndRotation(Offset, Rot);
    ToolMesh->SetRelativeScale3D(Scale);
    ToolMID = UMaterialInstanceDynamic::Create(ToolMaterial(), this);
    ToolMID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
    ToolMID->SetVectorParameterValue(TEXT("Tier"), Tier);
    ToolMID->SetScalarParameterValue(TEXT("TierAmt"), 1.f);
    for (int32 i = 0; i < ToolMesh->GetNumMaterials(); ++i) ToolMesh->SetMaterial(i, ToolMID);
    ShowPrimitives(false);
    return true;
}

void AHandItem::ShowPrimitives(bool bShow)
{
    TArray<UStaticMeshComponent*> Parts;
    GetComponents<UStaticMeshComponent>(Parts);
    for (UStaticMeshComponent* P : Parts) if (P && P != ToolMesh) P->SetVisibility(bShow);
}

void AHandItem::SetTierColor(const FLinearColor& Tier)
{
    if (ToolMID) ToolMID->SetVectorParameterValue(TEXT("Tier"), Tier);
    else for (UStaticMeshComponent* P : TierParts) Tint(P, Tier);
}

void AHandItem::Tint(UStaticMeshComponent* Part, const FLinearColor& Color)
{
    UMaterialInterface* Base = ToolMaterial();
    if (!Part || !Base) return;
    UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Part);
    MID->SetVectorParameterValue(TEXT("Color"), Color);
    Part->SetMaterial(0, MID);
}

void AHandItem::SetClip(USceneComponent* InAnchor, const FVector& InOffset)
{
    Anchor = InAnchor;
    ClipOffset = InOffset;
    Release();
}

// Only the clip point moves: the item's own mesh keeps its size, so nothing visibly shrinks
void AHandItem::SetClipScale(float Scale)
{
    ClipScale = Scale;
    USceneComponent* A = Anchor.Get();
    // Only while it hangs on its clip; a held or floating item is left where it is
    if (!HeldBy.IsValid() && A && GetRootComponent() && GetRootComponent()->GetAttachParent() == A)
    {
        SetActorRelativeLocation(DiveGearLayout::ScaleClip(ClipOffset, ClipScale));
    }
}

bool AHandItem::CanBeGrabbedBy(const USceneComponent* Hand) const
{
    return Hand && !IsHidden() && !HeldBy.IsValid()
        && FVector::DistSquared(Hand->GetComponentLocation(), GetActorLocation()) <= FMath::Square(18.f);
}

void AHandItem::Grab(USceneComponent* Hand, USceneComponent* Aim)
{
    HeldBy = Hand;
    // The item's handle sits in the fist (the grip pose) and it points along the controller ray (the aim pose)
    AttachToComponent(Hand, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
    const FQuat Ray = Aim ? Hand->GetComponentQuat().Inverse() * Aim->GetComponentQuat() : FQuat::Identity;
    SetActorRelativeLocation(-Ray.RotateVector(GripPoint()));
    SetActorRelativeRotation(Ray);
}

void AHandItem::Release()
{
    HeldBy.Reset();
    if (USceneComponent* A = Anchor.Get())
    {
        AttachToComponent(A, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
        SetActorRelativeLocation(DiveGearLayout::ScaleClip(ClipOffset, ClipScale));
    }
}

void AHandItem::Float(const FVector& Where)
{
    DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    SetActorLocation(Where);
}

// ---------------- scooter ----------------
ADiveScooter::ADiveScooter()
{
    const TCHAR* Cyl = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
    const TCHAR* Cube = TEXT("/Engine/BasicShapes/Cube.Cube");
    TierParts.Add(AddPart(TEXT("Hull"), Cyl, FVector(16.f, 0.f, -4.f), FRotator(90.f, 0.f, 0.f), FVector(0.13f, 0.13f, 0.34f)));
    AddPart(TEXT("Nose"), Cyl, FVector(35.f, 0.f, -4.f), FRotator(90.f, 0.f, 0.f), FVector(0.08f, 0.08f, 0.05f));
    AddPart(TEXT("Guard"), Cyl, FVector(-3.f, 0.f, -4.f), FRotator(90.f, 0.f, 0.f), FVector(0.17f, 0.17f, 0.05f));
    AddPart(TEXT("Handle"), Cube, FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(0.03f, 0.14f, 0.03f));
}

// ---------------- flashlight ----------------
ADiveFlashlight::ADiveFlashlight()
{
    const TCHAR* Cyl = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
    TierParts.Add(AddPart(TEXT("Body"), Cyl, FVector(0.f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.035f, 0.035f, 0.14f)));
    TierParts.Add(AddPart(TEXT("Head"), Cyl, FVector(8.5f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.06f, 0.06f, 0.04f)));
    Beam = CreateDefaultSubobject<USpotLightComponent>(TEXT("Beam"));
    Beam->SetupAttachment(GetRootComponent());
    Beam->SetRelativeLocation(FVector(10.f, 0.f, 0.f));   // from the lens, not the handle
    Beam->SetMobility(EComponentMobility::Movable);
    Beam->SetCastShadows(false);              // one unshadowed movable light: cheap on Quest
    Beam->SetLightColor(FLinearColor(1.f, 0.95f, 0.85f));
    Beam->SetIntensity(0.f);
}

void ADiveFlashlight::SetTier(int32 InTier)
{
    if (InTier == Tier) return;
    Tier = InTier;
    const FLinearColor Col = TierColor(Tier, 2);
    const TCHAR* Path = Tier >= 2 ? TEXT("/Game/Tools/SM_Tool_Spotlight.SM_Tool_Spotlight") : TEXT("/Game/Tools/SM_Tool_Torch.SM_Tool_Torch");
    if (!UseToolMesh(Path, Col))
    {
        ShowPrimitives(true);
        SetTierColor(Col);
    }
}

void ADiveFlashlight::UpdateBeam(float Power, float Range, float ConeLo, float ConeHi)
{
    if (!Beam) return;
    const bool bLit = bOn && Power > 0.f;
    Beam->SetVisibility(bLit);
    if (!bLit) return;
    // cosines -> half angles in degrees; the dev full-bright mode passes negative cosines, so clamp to a wide cone
    const float Outer = FMath::Clamp(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(ConeLo, -1.f, 1.f))), 10.f, 80.f);
    const float Inner = FMath::Clamp(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(ConeHi, -1.f, 1.f))), 2.f, Outer - 1.f);
    Beam->SetOuterConeAngle(Outer);
    Beam->SetInnerConeAngle(Inner);
    Beam->SetAttenuationRadius(FMath::Min(Range, 20000.f));
    // longer reach needs more light to arrive with the same punch (the wide spotlight spreads it out again)
    const float Reach = FMath::Clamp(Range / 2500.f, 1.f, 6.f);
    Beam->SetIntensity(6000.f * Power * Reach * Reach);
}

void ADiveScooter::SetLook(int32 Level, int32 MaxLevel)
{
    const int32 Key = Level * 100 + MaxLevel;
    if (Key == LookKey) return;
    LookKey = Key;
    const FLinearColor Col = TierColor(FMath::Max(Level - 1, 0), FMath::Max(MaxLevel - 1, 1));
    if (!UseToolMesh(TEXT("/Game/Tools/SM_Tool_Scooter.SM_Tool_Scooter"), Col))
    {
        SetTierColor(Col);
    }
}

// ---------------- flare ----------------
AFlareShot::AFlareShot()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    // For fish, coral and props. The cave rock reads the flare from MPC_CaveLight instead.
    Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
    Light->SetupAttachment(RootComponent);
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetCastShadows(false);
    Light->SetLightColor(FLinearColor(1.f, 0.18f, 0.05f));
    Light->SetAttenuationRadius(1400.f);
}

UStaticMeshComponent* AFlareShot::AddShape(UStaticMesh* Mesh, UMaterialInterface* Material, const FLinearColor& Color)
{
    UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
    Part->SetupAttachment(RootComponent);
    Part->SetStaticMesh(Mesh);
    Part->SetCollisionProfileName(TEXT("NoCollision"));
    Part->SetCastShadow(false);
    Part->RegisterComponent();
    if (Material)
    {
        UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Material, Part);
        MID->SetVectorParameterValue(TEXT("Color"), Color);
        Part->SetMaterial(0, MID);
    }
    return Part;
}

void AFlareShot::BeginPlay()
{
    Super::BeginPlay();
    UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
    UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_FlareGlow.M_FlareGlow"));
    UMaterialInterface* Soft = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_FlareHalo.M_FlareHalo"));

    Casing = AddShape(Cyl, Glow, FLinearColor(0.35f, 0.015f, 0.01f));
    Casing->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));        // long axis along the shot
    Casing->SetRelativeScale3D(FVector(0.034f, 0.034f, 0.1f));    // 3.4 x 10 cm

    Core = AddShape(Ball, Glow, FLinearColor(12.f, 8.f, 3.5f));
    Core->SetRelativeLocation(FVector(5.5f, 0.f, 0.f));           // the burning end

    Halo = AddShape(Ball, Soft, FLinearColor(1.6f, 0.28f, 0.04f));
    Halo->SetRelativeLocation(FVector(5.5f, 0.f, 0.f));

    for (int32 i = 0; i < 6; ++i)
    {
        UStaticMeshComponent* Flame = AddShape(Cone, Glow, (i % 2) ? FLinearColor(7.f, 1.1f, 0.05f) : FLinearColor(5.f, 0.25f, 0.02f));
        Flame->SetUsingAbsoluteRotation(true);   // gas rises: flames point up whichever way the cartridge lies
        Flames.Add(Flame);
    }
    for (int32 i = 0; i < 28; ++i)
    {
        const bool bBubble = (i % 3) == 0;
        UStaticMeshComponent* Spark = AddShape(Ball, Glow, bBubble ? FLinearColor(0.35f, 0.45f, 0.55f) : FLinearColor(8.f, 1.6f, 0.1f));
        Spark->SetUsingAbsoluteLocation(true);   // left behind in the water
        Spark->SetUsingAbsoluteRotation(true);
        Spark->SetVisibility(false);
        Sparks.Add(Spark);
    }
    SparkState.SetNum(Sparks.Num());
}

void AFlareShot::UpdateLook(float DeltaSeconds, float Power)
{
    const float P = FMath::Max(Power, 0.05f);
    const FVector Hot = GetActorTransform().TransformPosition(FVector(5.5f, 0.f, 0.f));
    const float Flicker = FMath::PerlinNoise1D(Age * 14.f);

    Core->SetRelativeScale3D(FVector((0.05f + 0.008f * Flicker) * P));
    Halo->SetRelativeScale3D(FVector((0.42f + 0.07f * Flicker) * P));

    for (int32 i = 0; i < Flames.Num(); ++i)
    {
        const float Turn = i * 2.f * PI / Flames.Num() + Age * 1.7f;
        const float Lean = 24.f + 16.f * FMath::PerlinNoise1D(Age * 7.f + i * 3.1f);
        const float Length = FMath::Max(2.f, (11.f + 7.f * FMath::PerlinNoise1D(Age * 11.f + i * 7.7f)) * P);
        const FQuat Tip = FQuat(FVector(FMath::Cos(Turn), FMath::Sin(Turn), 0.f), FMath::DegreesToRadians(Lean));
        Flames[i]->SetWorldRotation(Tip);
        Flames[i]->SetWorldLocation(Hot + Tip.RotateVector(FVector(0.f, 0.f, Length * 0.45f)));
        Flames[i]->SetWorldScale3D(FVector(0.035f * P, 0.035f * P, Length / 100.f));
    }

    SparkTimer -= DeltaSeconds;
    while (SparkTimer <= 0.f && Power > 0.15f)
    {
        SparkTimer += 0.045f;
        FSpark& S = SparkState[NextSpark];
        const bool bBubble = (NextSpark % 3) == 0;
        S.Age = 0.f;
        S.Life = bBubble ? FMath::FRandRange(1.f, 1.8f) : FMath::FRandRange(0.4f, 1.1f);
        S.Size = bBubble ? FMath::FRandRange(1.2f, 3.f) : FMath::FRandRange(0.7f, 1.6f);
        S.Drift = FVector(FMath::FRandRange(-22.f, 22.f), FMath::FRandRange(-22.f, 22.f), bBubble ? FMath::FRandRange(45.f, 80.f) : FMath::FRandRange(-15.f, 35.f));
        Sparks[NextSpark]->SetWorldLocation(Hot);
        NextSpark = (NextSpark + 1) % Sparks.Num();
    }
    for (int32 i = 0; i < Sparks.Num(); ++i)
    {
        FSpark& S = SparkState[i];
        S.Age += DeltaSeconds;
        const bool bAlive = S.Age < S.Life;
        Sparks[i]->SetVisibility(bAlive);
        if (!bAlive) continue;
        const float Left = 1.f - S.Age / S.Life;
        Sparks[i]->SetWorldLocation(Sparks[i]->GetComponentLocation() + S.Drift * DeltaSeconds);
        Sparks[i]->SetWorldScale3D(FVector(S.Size * ((i % 3) == 0 ? 1.f : Left) / 100.f));
    }
}

float AFlareShot::GetPower() const
{
    const float FadeOut = FMath::Clamp((BurnSeconds - Age) / 4.f, 0.f, 1.f);
    return FadeOut * (0.85f + 0.15f * FMath::PerlinNoise1D(Age * 9.f));
}

void AFlareShot::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;
    if (Age >= BurnSeconds) { Destroy(); return; }
    Light->SetIntensity(9000.f * GetPower());
    UpdateLook(DeltaSeconds, GetPower());
    if (bStuck) return;

    // Tumbles while it flies, settling as the water stops it
    AddActorLocalRotation(FRotator(FMath::Min(Velocity.Size() * 0.25f, 260.f) * DeltaSeconds, 0.f, 0.f));

    Velocity *= FMath::Exp(-1.3f * DeltaSeconds);   // water drag
    Velocity.Z -= 60.f * DeltaSeconds;              // slowly sinks
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(Flare), false, this);
    if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0)) Params.AddIgnoredActor(P);
    const FVector From = GetActorLocation();
    const FVector To = From + Velocity * DeltaSeconds;
    if (GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(5.f), Params))
    {
        SetActorLocation(Hit.Location + Hit.Normal * 4.f);
        bStuck = true;
    }
    else
    {
        SetActorLocation(To);
    }
}

// ---------------- shop items ----------------
FVector ASupplyItem::GripPoint() const
{
    return (ItemId == SupplyItems::FlareGun || ItemId == SupplyItems::Harpoon) ? FVector(-3.f, 0.f, -4.f) : FVector::ZeroVector;
}

ASupplyItem::ASupplyItem()
{
    PrimaryActorTick.bCanEverTick = true;
}

void ASupplyItem::Init(FName InItemId)
{
    ItemId = InItemId;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    auto Part = [this](UStaticMesh* Mesh, const FVector& At, const FRotator& Rot, const FVector& Scale, const FLinearColor& Color)
    {
        UStaticMeshComponent* P = NewObject<UStaticMeshComponent>(this);
        P->SetupAttachment(Root);
        P->SetStaticMesh(Mesh);
        P->SetRelativeLocation(At);
        P->SetRelativeRotation(Rot);
        P->SetRelativeScale3D(Scale);
        P->SetCollisionProfileName(TEXT("NoCollision"));
        P->SetCastShadow(false);
        P->RegisterComponent();
        Tint(P, Color);
    };
    const FLinearColor Orange(0.8f, 0.2f, 0.02f), Black(0.02f, 0.02f, 0.02f), Olive(0.08f, 0.1f, 0.04f);
    const FLinearColor Blue(0.02f, 0.15f, 0.5f), Yellow(0.95f, 0.75f, 0.05f);
    if (ItemId == SupplyItems::Fins)
    {
        for (const float Side : { 5.f, -5.f })
        {
            Part(Cube, FVector(0.f, Side, 2.f), FRotator::ZeroRotator, FVector(0.04f, 0.07f, 0.24f), Blue);
            Part(Cube, FVector(0.f, Side, -12.f), FRotator::ZeroRotator, FVector(0.06f, 0.08f, 0.07f), Black);
        }
    }
    else if (ItemId == SupplyItems::Scooter)
    {
        Part(Cyl, FVector::ZeroVector, FRotator(0.f, 0.f, 90.f), FVector(0.11f, 0.11f, 0.24f), Yellow);
        Part(Cyl, FVector(0.f, 14.f, 0.f), FRotator(0.f, 0.f, 90.f), FVector(0.14f, 0.14f, 0.04f), Black);
    }
    else if (ItemId == SupplyItems::AirTank)
    {
        Part(Cyl, FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.1f, 0.1f, 0.26f), Yellow);
        Part(Cyl, FVector(0.f, 0.f, 15.f), FRotator::ZeroRotator, FVector(0.04f, 0.04f, 0.05f), Black);
    }
    else if (ItemId == SupplyItems::GlowStick)
    {
        for (int32 i = 0; i < 4; ++i)
        {
            UStaticMeshComponent* S = NewObject<UStaticMeshComponent>(this);
            S->SetupAttachment(Root); S->SetStaticMesh(Cyl);
            S->SetRelativeLocation(FVector(0.f, (i - 1.5f) * 2.2f, 0.f)); S->SetRelativeScale3D(FVector(0.02f, 0.02f, 0.14f));
            S->SetCollisionProfileName(TEXT("NoCollision")); S->SetCastShadow(false); S->RegisterComponent();
            Tint(S, i % 2 ? FLinearColor(0.1f, 0.9f, 0.15f) : FLinearColor(0.7f, 0.9f, 0.1f));
        }
    }
    else if (ItemId == SupplyItems::MedKit)
    {
        Part(Cube, FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.16f, 0.07f, 0.11f), FLinearColor(0.85f, 0.85f, 0.85f));
        Part(Cube, FVector(0.f, 3.6f, 0.f), FRotator::ZeroRotator, FVector(0.1f, 0.01f, 0.025f), FLinearColor(0.9f, 0.05f, 0.03f));
        Part(Cube, FVector(0.f, 3.6f, 0.f), FRotator::ZeroRotator, FVector(0.025f, 0.01f, 0.1f), FLinearColor(0.9f, 0.05f, 0.03f));
    }
    else if (ItemId == SupplyItems::Harpoon)
    {
        Part(Cube, FVector(-3.f, 0.f, -5.f), FRotator(-15.f, 0.f, 0.f), FVector(0.03f, 0.025f, 0.09f), Black);         // grip
        Part(Cyl, FVector(10.f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.035f, 0.035f, 0.32f), Olive);           // barrel
        Part(Cube, FVector(3.f, 0.f, 2.5f), FRotator::ZeroRotator, FVector(0.14f, 0.03f, 0.03f), Black);               // sight rail
        Part(Cyl, FVector(26.f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.012f, 0.012f, 0.1f), FLinearColor(0.6f, 0.6f, 0.65f));   // bolt tip
    }
    else if (ItemId == SupplyItems::TorchUpgrade || ItemId == SupplyItems::FlareUpgrade)
    {
        const bool bTorch = ItemId == SupplyItems::TorchUpgrade;
        Part(Cube, FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.1f, 0.07f, 0.03f), Black);
        Part(Cyl, FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(0.05f, 0.05f, 0.02f), bTorch ? FLinearColor(0.9f, 0.9f, 0.6f) : Orange);
    }
    else if (ItemId == SupplyItems::Spotlight)
    {
        Part(Cube, FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.1f, 0.07f, 0.03f), Black);
        Part(Cyl, FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(0.06f, 0.06f, 0.02f), TierColor(2, 2));
    }
    else    // flare gun (give each new item its own shape here)
    {
        Part(Cube, FVector(-3.f, 0.f, -5.f), FRotator(-15.f, 0.f, 0.f), FVector(0.03f, 0.025f, 0.09f), Black);
        Part(Cyl, FVector(4.f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.045f, 0.045f, 0.13f), Orange);
    }

    // Modelled versions replace the primitives where a mesh has been imported; their colour follows the upgrade tier
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (ItemId == SupplyItems::FlareGun)
    {
        UseToolMesh(TEXT("/Game/Tools/SM_Tool_FlareGun.SM_Tool_FlareGun"), TierColor(Progress && Progress->Owns(SupplyItems::FlareUpgrade) ? 1 : 0, 1));
    }
    else if (ItemId == SupplyItems::Harpoon)
    {
        UseToolMesh(TEXT("/Game/Tools/SM_Tool_Harpoon.SM_Tool_Harpoon"), FLinearColor(0.1f, 0.14f, 0.06f));
    }
    else if (ItemId == SupplyItems::TorchUpgrade)
    {
        UseToolMesh(TEXT("/Game/Tools/SM_Tool_Torch.SM_Tool_Torch"), TierColor(1, 2));
    }
    else if (ItemId == SupplyItems::Spotlight)
    {
        UseToolMesh(TEXT("/Game/Tools/SM_Tool_Spotlight.SM_Tool_Spotlight"), TierColor(2, 2));
    }
    else if (ItemId == SupplyItems::FlareUpgrade)
    {
        UseToolMesh(TEXT("/Game/Tools/SM_Tool_FlareGun.SM_Tool_FlareGun"), TierColor(1, 1), FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.8f));
    }
    else if (ItemId == SupplyItems::GlowStick)
    {
        if (UStaticMesh* Stick = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Tools/SM_Tool_GlowStick.SM_Tool_GlowStick")))
        {
            ShowPrimitives(false);
            for (int32 i = 0; i < 4; ++i)
            {
                UStaticMeshComponent* S = NewObject<UStaticMeshComponent>(this);
                S->SetupAttachment(Root); S->SetStaticMesh(Stick);
                S->SetRelativeLocation(FVector(0.f, 0.f, (i - 1.5f) * 2.4f));
                S->SetCollisionProfileName(TEXT("NoCollision")); S->SetCastShadow(false); S->RegisterComponent();
                UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ToolMaterial(), S);
                MID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
                MID->SetVectorParameterValue(TEXT("Tier"), i % 2 ? FLinearColor(0.1f, 0.9f, 0.15f) : FLinearColor(0.7f, 0.9f, 0.1f));
                MID->SetScalarParameterValue(TEXT("TierAmt"), 1.f);
                for (int32 m = 0; m < S->GetNumMaterials(); ++m) S->SetMaterial(m, MID);
            }
        }
    }
}

void ASupplyItem::RefreshLook()
{
    if (ItemId != SupplyItems::FlareGun) return;
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const int32 Key = Progress && Progress->Owns(SupplyItems::FlareUpgrade) ? 1 : 0;
    if (Key == LookKey) return;
    LookKey = Key;
    SetTierColor(TierColor(Key, 1));
}

void ASupplyItem::Buzz(EControllerHand Hand, float Strength, float Seconds)
{
    if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
    {
        PC->SetHapticsByValue(1.f, Strength, Hand);
        FTimerHandle T;
        PC->GetWorldTimerManager().SetTimer(T, FTimerDelegate::CreateWeakLambda(PC, [PC, Hand]() { PC->SetHapticsByValue(0.f, 0.f, Hand); }), Seconds, false);
    }
}

// The item is used up: out of the carry slot and gone
void ASupplyItem::Spend()
{
    if (UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this))
    {
        if (SlotIndex != INDEX_NONE) Progress->SetSlotItem(SlotIndex, NAME_None);
    }
    Destroy();
}

void ASupplyItem::Use(EControllerHand Hand)
{
    if (bOnShelf) return;
    if (ItemId == SupplyItems::FlareGun) UseFlareGun(Hand);
    else if (ItemId == SupplyItems::Harpoon) UseHarpoon(Hand);
    else if (ItemId == SupplyItems::GlowStick) UseGlowStick(Hand);
    else if (ItemId == SupplyItems::MedKit) UseMedKit(Hand);
}

void ASupplyItem::UseFlareGun(EControllerHand Hand)
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const bool bUp = Progress && Progress->Owns(SupplyItems::FlareUpgrade);
    if (Charges < 0) Charges = bUp ? 3 : 1;
    const float Now = GetWorld()->GetTimeSeconds();
    if (Now < NextShotTime) return;
    NextShotTime = Now + 1.5f;

    const FVector Muzzle = GetActorLocation() + GetActorForwardVector() * 14.f;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AFlareShot* Shot = GetWorld()->SpawnActor<AFlareShot>(Muzzle, GetActorRotation(), Params))
    {
        Shot->BurnSeconds = bUp ? 55.f : 25.f;     // the upgrade burns longer, throws further and lights more rock
        Shot->LightRange = bUp ? 3400.f : 1800.f;
        Shot->Launch(GetActorForwardVector() * (bUp ? 1.35f : 1.f));
    }
    Buzz(Hand, 1.f, 0.15f);
    if (--Charges <= 0) Spend();     // the plain gun is one shot; the upgraded one holds three
}

void ASupplyItem::UseHarpoon(EControllerHand Hand)
{
    const float Now = GetWorld()->GetTimeSeconds();
    if (Now < NextShotTime) return;
    NextShotTime = Now + 1.6f;       // reload
    const FVector Muzzle = GetActorLocation() + GetActorForwardVector() * 34.f;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AHarpoonShot* Bolt = GetWorld()->SpawnActor<AHarpoonShot>(Muzzle, GetActorRotation(), Params))
    {
        Bolt->Launch(GetActorForwardVector(), 2200.f);
    }
    Buzz(Hand, 1.f, 0.12f);
}

void ASupplyItem::UseMedKit(EControllerHand Hand)
{
    UBreathSubsystem* B = GetWorld() ? GetWorld()->GetSubsystem<UBreathSubsystem>() : nullptr;
    if (!B || B->GetHealth() >= B->GetMaxHealth() - 0.5f) { Buzz(Hand, 0.2f, 0.05f); return; }    // nothing to fix: keep it
    B->Heal(60.f);
    Buzz(Hand, 0.7f, 0.25f);
    Spend();
}

void ASupplyItem::UseGlowStick(EControllerHand Hand)
{
    const float Now = GetWorld()->GetTimeSeconds();
    if (Now < NextShotTime) return;
    NextShotTime = Now + 0.6f;
    if (Charges < 0) Charges = 4;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AGlowStick* Stick = GetWorld()->SpawnActor<AGlowStick>(GetActorLocation() + GetActorForwardVector() * 12.f, GetActorRotation(), Params))
    {
        Stick->Toss(GetActorForwardVector() * 260.f);
    }
    Buzz(Hand, 0.4f, 0.08f);
    if (--Charges <= 0) Spend();
}

void ASupplyItem::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bDropped && !IsHeld())
    {
        FHitResult Hit;
        const FVector From = GetActorLocation();
        const FVector To = From - FVector(0.f, 0.f, 25.f * DeltaSeconds);
        FCollisionQueryParams Params(SCENE_QUERY_STAT(DroppedItem), false, this);
        if (!GetWorld()->LineTraceSingleByChannel(Hit, From, To - FVector(0.f, 0.f, 6.f), ECC_Pawn, Params)) SetActorLocation(To);
    }
}

// ---------------- gear component ----------------
UDiveGearComponent::UDiveGearComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UDiveGearComponent::Setup(USceneComponent* InAnchor)
{
    Anchor = InAnchor;
    const FString Map = UGameplayStatics::GetCurrentLevelName(this);
    bInHub = Map.Contains(TEXT("Hub"));
    bInCave = Map.Contains(TEXT("Cave")) && !bInHub;   // the cave game's hub is dry: no torch or cave air there
    StartTransform = GetOwner()->GetActorTransform();

    FActorSpawnParameters Params;
    Params.Owner = GetOwner();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (bInCave)
    {
        CaveLight = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Levels/Cave/MPC_CaveLight.MPC_CaveLight"));
        Torch = GetWorld()->SpawnActor<ADiveFlashlight>(Params);
        if (Torch)
        {
            Torch->SetClip(InAnchor, DiveGearLayout::TorchClip);
            Torch->SetClipScale(HolsterScale);
        }
    }
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    for (int32 i = 0; i < SupplyItems::NumCarrySlots; ++i)
    {
        UStaticMeshComponent* Mark = NewObject<UStaticMeshComponent>(GetOwner());
        Mark->SetupAttachment(InAnchor);
        Mark->SetStaticMesh(Cube);
        Mark->SetRelativeLocation(DiveGearLayout::ScaleClip(SlotOffset(i), HolsterScale));
        Mark->SetRelativeScale3D(FVector(0.035f));
        Mark->SetCollisionProfileName(TEXT("NoCollision"));
        Mark->SetCastShadow(false);
        Mark->RegisterComponent();
        Mark->SetVisibility(false);
        SlotMarks.Add(Mark);
    }
    // Equipment and whatever was in the carry slots come with you between levels
    UpdateEquipment();
    SpawnCarried();
}

void UDiveGearComponent::SetHolsterScale(float Scale)
{
    // Skip when nothing changed, so a settled holster costs nothing per frame
    if (FMath::IsNearlyEqual(Scale, HolsterScale, 0.0005f)) return;
    HolsterScale = Scale;

    for (int32 i = 0; i < SlotMarks.Num(); ++i)
    {
        if (SlotMarks[i]) SlotMarks[i]->SetRelativeLocation(DiveGearLayout::ScaleClip(SlotOffset(i), Scale));
    }
    if (Torch) Torch->SetClipScale(Scale);
    if (Scooter) Scooter->SetClipScale(Scale);
    for (ASupplyItem* Item : Items)
    {
        if (IsValid(Item)) Item->SetClipScale(Scale);
    }
}

// Puts an item actor in every open, filled carry slot that doesn't have one yet
void UDiveGearComponent::SpawnCarried()
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (!Progress) return;
    for (int32 i = 0; i < SupplyItems::NumCarrySlots; ++i)
    {
        const FName Id = Progress->GetSlotItem(i);
        if (Id.IsNone() || !Progress->IsSlotOpen(i)) continue;
        if (Items.ContainsByPredicate([i](const TObjectPtr<ASupplyItem>& It) { return IsValid(It) && It->SlotIndex == i; })) continue;
        if (ASupplyItem* Item = SpawnItem(Id)) Stow(Item, i);
    }
}

// Makes the world match the equipment slots (changed from the Character page or the shop)
void UDiveGearComponent::UpdateEquipment()
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    USceneComponent* A = Anchor.Get();
    if (!Progress || !A) return;

    // One still in the hand from the shop counter isn't on the body yet
    auto Buying = [this](FName Id)
    {
        return Items.ContainsByPredicate([Id](const TObjectPtr<ASupplyItem>& It) { return IsValid(It) && It->bFresh && It->ItemId == Id; });
    };
    FActorSpawnParameters Params;
    Params.Owner = GetOwner();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    const bool bScooter = Progress->IsEquipped(SupplyItems::Scooter) && !Buying(SupplyItems::Scooter);
    if (bScooter && !Scooter)
    {
        Scooter = GetWorld()->SpawnActor<ADiveScooter>(Params);
        if (Scooter)
        {
            Scooter->SetClip(A, DiveGearLayout::ScooterClip);   // equipment slot: right hip
            Scooter->SetClipScale(HolsterScale);
        }
    }
    else if (!bScooter && Scooter) { Scooter->Destroy(); Scooter = nullptr; }

}

ASupplyItem* UDiveGearComponent::SpawnItem(FName ItemId)
{
    FActorSpawnParameters Params;
    Params.Owner = GetOwner();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ASupplyItem* Item = GetWorld()->SpawnActor<ASupplyItem>(Params);
    if (Item) { Item->Init(ItemId); Items.Add(Item); }
    return Item;
}

FVector UDiveGearComponent::SlotOffset(int32 Slot)
{
    // Relative to the chest strap (full size; DiveGearLayout::ScaleClip at use): X forward, Y right, Z up. Right thigh, left thigh.
    return Slot == 0 ? DiveGearLayout::CarrySlotRight : DiveGearLayout::CarrySlotLeft;
}

FVector UDiveGearComponent::SlotLocation(int32 Slot) const
{
    const USceneComponent* A = Anchor.Get();
    return A ? A->GetComponentTransform().TransformPosition(DiveGearLayout::ScaleClip(SlotOffset(Slot), HolsterScale)) : FVector::ZeroVector;
}

bool UDiveGearComponent::IsSlotReachable(int32 Slot) const
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    return Progress && Progress->IsSlotOpen(Slot);
}

int32 UDiveGearComponent::FreeSlotNear(const FVector& Where, float MaxDist) const
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (!Progress) return INDEX_NONE;
    int32 Best = INDEX_NONE;
    float BestDist = MaxDist;
    for (int32 i = 0; i < SupplyItems::NumCarrySlots; ++i)
    {
        if (!Progress->GetSlotItem(i).IsNone() || !IsSlotReachable(i)) continue;
        const float D = FVector::Dist(SlotLocation(i), Where);
        if (D <= BestDist) { BestDist = D; Best = i; }
    }
    return Best;
}

void UDiveGearComponent::Stow(ASupplyItem* Item, int32 Slot)
{
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (!Item || !Progress) return;
    if (Item->SlotIndex != INDEX_NONE && Item->SlotIndex != Slot) Progress->SetSlotItem(Item->SlotIndex, NAME_None);
    Item->SlotIndex = Slot;
    Item->bFresh = Item->bDropped = Item->bOnShelf = false;
    Progress->SetSlotItem(Slot, Item->ItemId);
    Item->SetClip(Anchor.Get(), SlotOffset(Slot));
    Item->SetClipScale(HolsterScale);
}

void UDiveGearComponent::SpawnShop()
{
    // Beside the dive board, so no level edit is needed
    TActorIterator<ADiveSiteBoard> It(GetWorld());
    if (!It) return;
    const FTransform Board = It->GetActorTransform();
    const FVector Where = Board.TransformPositionNoScale(FVector(60.f, -310.f, 0.f));
    const FRotator Facing = Board.Rotator() + FRotator(0.f, 25.f, 0.f);
    Shop = GetWorld()->SpawnActor<ASupplyShop>(Where, Facing);
}

AHandItem* UDiveGearComponent::HeldIn(const USceneComponent* Hand) const
{
    if (Torch && Torch->IsHeldBy(Hand)) return Torch;
    if (Scooter && Scooter->IsHeldBy(Hand)) return Scooter;
    for (ASupplyItem* Item : Items) if (IsValid(Item) && Item->IsHeldBy(Hand)) return Item;
    return nullptr;
}

bool UDiveGearComponent::IsHolding(const USceneComponent* Hand) const { return HeldIn(Hand) != nullptr; }

bool UDiveGearComponent::TryGrab(USceneComponent* Hand, USceneComponent* Aim)
{
    if (!Hand || HeldIn(Hand)) return false;
    // The nearest thing within reach: equipment, a carried or dropped item, or one on the shop counter
    TArray<AHandItem*> Candidates;
    if (Torch) Candidates.Add(Torch);
    if (Scooter) Candidates.Add(Scooter);
    for (ASupplyItem* Item : Items) if (IsValid(Item)) Candidates.Add(Item);
    if (Shop) for (ASupplyItem* Item : Shop->Shelf) if (IsValid(Item)) Candidates.Add(Item);

    AHandItem* Best = nullptr;
    float BestDist = TNumericLimits<float>::Max();
    for (AHandItem* Item : Candidates)
    {
        const float D = FVector::DistSquared(Item->GetActorLocation(), Hand->GetComponentLocation());
        if (Item->CanBeGrabbedBy(Hand) && D < BestDist) { Best = Item; BestDist = D; }
    }
    if (!Best) return false;

    if (ASupplyItem* Item = Cast<ASupplyItem>(Best))
    {
        if (Item->bOnShelf)
        {
            // Picking it up buys it
            UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
            if (!Progress || !Progress->BuyItem(Item->ItemId)) return false;
            Item->bOnShelf = false;
            Item->bFresh = true;
            Shop->Shelf.Remove(Item);
            Shop->Pending.Add(Item->ItemId);
            Items.Add(Item);
            Shop->Refresh();
        }
        Item->bDropped = false;
    }
    Best->Grab(Hand, Aim);
    return true;
}

bool UDiveGearComponent::TryRelease(const USceneComponent* Hand)
{
    AHandItem* Held = HeldIn(Hand);
    if (!Held) return false;
    const FVector Where = Held->GetActorLocation();
    const USceneComponent* A = Anchor.Get();

    ASupplyItem* Item = Cast<ASupplyItem>(Held);
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (!Item || !Progress) { Held->Release(); return true; }   // flashlight and scooter always return to their slot

    const FSupplyItem* Info = SupplyItems::Find(Item->ItemId);
    Item->Release();   // detaches the hand; where it goes is decided below

    // On the shop counter?
    bool bAtShop = false;
    if (Shop)
    {
        const FVector L = Shop->GetActorTransform().InverseTransformPositionNoScale(Where);
        bAtShop = FMath::Abs(L.X - 10.f) < 40.f && FMath::Abs(L.Y) < 160.f && L.Z > 70.f && L.Z < 160.f;
    }

    if (Item->bFresh && Info)
    {
        bool bReturn = bAtShop && (!A || FVector::Dist(Where, A->GetComponentLocation()) >= 45.f);
        int32 Slot = INDEX_NONE;
        if (!bReturn && Info->Slot == EGearSlot::None)
        {
            Slot = FreeSlotNear(Where, 1000.f);
            bReturn = Slot == INDEX_NONE;        // no room: money back
        }
        if (Shop) Shop->Pending.Remove(Item->ItemId);
        if (bReturn) Progress->ReturnItem(Item->ItemId);
        if (!bReturn && Slot != INDEX_NONE) Stow(Item, Slot);
        else
        {
            if (!bReturn) Progress->EquipPurchase(Item->ItemId);   // equipment goes straight to its own slot
            Items.Remove(Item);
            Item->Destroy();
        }
        RestockShop();
        return true;
    }

    int32 Slot = FreeSlotNear(Where, 18.f);
    if (Slot == INDEX_NONE && Item->SlotIndex != INDEX_NONE && IsSlotReachable(Item->SlotIndex)
        && FVector::Dist(Where, SlotLocation(Item->SlotIndex)) < 18.f)
    {
        Slot = Item->SlotIndex;                        // back where it came from
    }
    if (Slot != INDEX_NONE) { Stow(Item, Slot); return true; }

    // Anywhere else: it leaves the inventory and stays in the water
    if (Item->SlotIndex != INDEX_NONE) Progress->SetSlotItem(Item->SlotIndex, NAME_None);
    Item->SlotIndex = INDEX_NONE;
    Item->Float(Where);
    Item->bDropped = true;
    return true;
}

void UDiveGearComponent::StopUse(const USceneComponent* Hand)
{
    if (AHandItem* Held = HeldIn(Hand)) Held->StopUse();
}

bool UDiveGearComponent::GetScooterThrust(FVector& Direction) const
{
    if (!Scooter || !Scooter->IsRunning()) return false;
    Direction = Scooter->GetActorForwardVector();
    return true;
}

bool UDiveGearComponent::TryUse(const USceneComponent* Hand, EControllerHand HandId)
{
    AHandItem* Held = HeldIn(Hand);
    if (!Held) return false;
    if (bTorchSuppressed && Held == Torch) return true;   // pressing menu buttons must not switch the light
    Held->Use(HandId);
    return true;
}

bool UDiveGearComponent::GiveItem(FName ItemId)
{
    const FSupplyItem* Info = SupplyItems::Find(ItemId);
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (!Info || !Progress) return false;
    if (Info->Slot != EGearSlot::None) { Progress->DebugGiveEquipment(ItemId); return true; }
    for (int32 i = 0; i < SupplyItems::NumCarrySlots; ++i)
    {
        if (!Progress->GetSlotItem(i).IsNone() || !Progress->IsSlotOpen(i)) continue;
        if (ASupplyItem* Item = SpawnItem(ItemId)) { Stow(Item, i); return true; }
    }
    return false;
}

void UDiveGearComponent::DropSlot(int32 Slot)
{
    for (ASupplyItem* Item : Items)
    {
        if (!IsValid(Item) || Item->SlotIndex != Slot) continue;
        if (UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this)) Progress->SetSlotItem(Slot, NAME_None);
        Item->SlotIndex = INDEX_NONE;
        Item->SetActorHiddenInGame(false);
        Item->Float(Item->GetActorLocation());
        Item->bDropped = true;
        return;
    }
}

void UDiveGearComponent::UseSlot(int32 Slot)
{
    for (ASupplyItem* Item : Items)
    {
        if (IsValid(Item) && Item->SlotIndex == Slot) { Item->Use(EControllerHand::Right); return; }
    }
}

void UDiveGearComponent::ToggleTorch() { if (Torch) Torch->Toggle(); }

void UDiveGearComponent::RestockShop()
{
    if (Shop) Shop->Refresh();
}

void UDiveGearComponent::UpdateSlotMarks()
{
    bool bHolding = false;
    for (ASupplyItem* Item : Items) if (IsValid(Item) && Item->IsHeld()) bHolding = true;
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    for (int32 i = 0; i < SlotMarks.Num(); ++i)
    {
        SlotMarks[i]->SetVisibility(bHolding && Progress && Progress->IsSlotOpen(i) && Progress->GetSlotItem(i).IsNone());
    }
}

void UDiveGearComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    if (bInHub && !Shop && ShopDelay > 0.f)
    {
        ShopDelay -= DeltaTime;
        if (ShopDelay <= 0.f) SpawnShop();
    }
    Items.RemoveAll([](const TObjectPtr<ASupplyItem>& I) { return !IsValid(I); });
    UpdateEquipment();
    SpawnCarried();
    UpdateSlotMarks();
    UpdateToolLooks();
    if (Shop)
    {
        const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
        if (Progress && Progress->GetBalance() != ShopBalance) { ShopBalance = Progress->GetBalance(); Shop->Refresh(); }
    }
    if (bInCave)
    {
        UpdateCaveLight();
        UpdateAir(DeltaTime);
    }
}

bool UDiveGearComponent::GetTorchBeam(FVector& Position, FVector& Direction) const
{
    if (!Torch || !Torch->IsOn() || bTorchSuppressed) return false;
    Position = Torch->GetActorLocation();
    Direction = Torch->GetActorForwardVector();
    return true;
}

// Tools show their upgrade tier in their colour: stock yellow, middle blue, top purple
void UDiveGearComponent::UpdateToolLooks()
{
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    if (!Progress) return;
    if (Torch) Torch->SetTier(Progress->Owns(SupplyItems::Spotlight) ? 2 : Progress->Owns(SupplyItems::TorchUpgrade) ? 1 : 0);
    if (Scooter) Scooter->SetLook(Progress->GetLevel(EUpgrade::Scooter), UProgressionSubsystem::GetMaxLevel(EUpgrade::Scooter));
    for (ASupplyItem* Item : Items) if (IsValid(Item)) Item->RefreshLook();
}

void UDiveGearComponent::UpdateCaveLight()
{
    if (!CaveLight) return;
    auto Vec = [this](const TCHAR* Name, const FVector& V)
    {
        UKismetMaterialLibrary::SetVectorParameterValue(this, CaveLight, Name, FLinearColor(V.X, V.Y, V.Z, 0.f));
    };
    auto Num = [this](const TCHAR* Name, float V) { UKismetMaterialLibrary::SetScalarParameterValue(this, CaveLight, Name, V); };

    float TorchPower = 0.f;
    if (Torch && Torch->IsOn() && !bTorchSuppressed)
    {
        Vec(TEXT("TorchPos"), Torch->GetActorLocation());
        Vec(TEXT("TorchDir"), Torch->GetActorForwardVector());
        // The beam stutters now and then, more often the deeper you are
        const float T = GetWorld()->GetTimeSeconds();
        const float Deep = FMath::Clamp(-Torch->GetActorLocation().Z / 4500.f, 0.f, 1.f);
        const bool bStutter = FMath::PerlinNoise1D(T * 0.37f) > 0.62f - 0.2f * Deep;
        TorchPower = bStutter ? 0.55f + 0.45f * FMath::PerlinNoise1D(T * 23.f) : 1.f;
    }
    // The dive light upgrade throws the beam further and a little wider; the spotlight (which replaces the light)
    // reaches very far and spreads very wide
    const UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const bool bSpot = Progress && Progress->Owns(SupplyItems::Spotlight);
    const bool bBrighter = Progress && Progress->Owns(SupplyItems::TorchUpgrade);
    float Range = bSpot ? 16000.f : bBrighter ? 4300.f : 2500.f;
    float ConeLo = bSpot ? 0.28f : bBrighter ? 0.80f : 0.86f;
    float ConeHi = bSpot ? 0.62f : bBrighter ? 0.95f : 0.97f;
    if (bDevFullBright)
    {
        // Dev: light every wall around the diver, whatever the torch does
        if (const AActor* Owner = GetOwner()) Vec(TEXT("TorchPos"), Owner->GetActorLocation() + FVector(0.f, 0.f, 100.f));
        TorchPower = 1.f;
        Range = 120000.f; ConeLo = -1.3f; ConeHi = -1.2f;
    }
    Num(TEXT("TorchOn"), TorchPower);
    Num(TEXT("TorchRange"), Range);
    Num(TEXT("TorchConeLo"), ConeLo);
    Num(TEXT("TorchConeHi"), ConeHi);
    if (Torch) Torch->UpdateBeam(TorchPower, Range, ConeLo, ConeHi);

    float FlarePower = 0.f;
    for (TActorIterator<AFlareShot> It(GetWorld()); It; ++It)
    {
        if (It->GetPower() >= FlarePower) { FlarePower = It->GetPower(); Vec(TEXT("FlarePos"), It->GetActorLocation()); Num(TEXT("FlareRange"), It->LightRange); }
    }
    Num(TEXT("FlarePower"), FlarePower);

    // Glow sticks: the four nearest light the rock around them (w = brightness)
    TArray<const AGlowStick*> Sticks;
    for (TActorIterator<AGlowStick> It(GetWorld()); It; ++It) Sticks.Add(*It);
    const FVector Me = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
    Sticks.Sort([&Me](const AGlowStick& A, const AGlowStick& B) { return FVector::DistSquared(A.GetActorLocation(), Me) < FVector::DistSquared(B.GetActorLocation(), Me); });
    for (int32 i = 0; i < 4; ++i)
    {
        const FName Key = *FString::Printf(TEXT("GlowPos%d"), i);
        if (Sticks.IsValidIndex(i))
        {
            const FVector P = Sticks[i]->GetActorLocation();
            UKismetMaterialLibrary::SetVectorParameterValue(this, CaveLight, Key, FLinearColor(P.X, P.Y, P.Z, 0.f));
            Num(*FString::Printf(TEXT("GlowPow%d"), i), Sticks[i]->GetPower());
        }
        else Num(*FString::Printf(TEXT("GlowPow%d"), i), 0.f);
    }
}

void UDiveGearComponent::UpdateAir(float DeltaTime)
{
    UBreathSubsystem* Breath = GetWorld()->GetSubsystem<UBreathSubsystem>();
    APawn* Pawn = Cast<APawn>(GetOwner());
    if (!Breath || !Pawn) return;

    // Air pockets are actors tagged "AirPocket" in the level
    TArray<AActor*> Pockets;
    UGameplayStatics::GetAllActorsWithTag(this, TEXT("AirPocket"), Pockets);
    for (const AActor* P : Pockets)
    {
        if (FVector::DistSquared(P->GetActorLocation(), Pawn->GetActorLocation() + FVector(0, 0, 100)) < FMath::Square(350.f))
        {
            Breath->Refill();
        }
    }

    // In open water an empty diver floats up. Under a rock ceiling that would trap them, so they black out
    // and come to at the start instead.
    NoAirSeconds = Breath->IsOutOfBreath() ? NoAirSeconds + DeltaTime : 0.f;
    if (NoAirSeconds > 6.f)
    {
        NoAirSeconds = 0.f;
        Pawn->SetActorTransform(StartTransform, false, nullptr, ETeleportType::TeleportPhysics);
        Breath->Refill();
        if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
        {
            if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, 3.f, FLinearColor::Black);
        }
    }
}

void UDiveGearComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    // Something paid for but still in the hand is kept: equipment is put on, a supply goes in a free slot (or is refunded)
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    for (ASupplyItem* Item : Items)
    {
        if (!IsValid(Item)) continue;
        const FSupplyItem* Info = SupplyItems::Find(Item->ItemId);
        if (Item->bFresh && Progress && Info)
        {
            if (Info->Slot != EGearSlot::None) Progress->EquipPurchase(Item->ItemId);
            else
            {
                const int32 Free = FreeSlotNear(Item->GetActorLocation(), TNumericLimits<float>::Max());
                if (Free != INDEX_NONE) Progress->SetSlotItem(Free, Item->ItemId);
                else Progress->ReturnItem(Item->ItemId);
            }
        }
        Item->Destroy();
    }
    if (Torch) Torch->Destroy();
    if (Scooter) Scooter->Destroy();
    if (Shop) Shop->Destroy();
    Super::EndPlay(EndPlayReason);
}

// ---------------- console (desktop testing) ----------------
static UDiveGearComponent* FindGear(UWorld* World)
{
    APawn* Pawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
    return Pawn ? Pawn->FindComponentByClass<UDiveGearComponent>() : nullptr;
}
static FAutoConsoleCommandWithWorld GTorchToggle(TEXT("Torch.Toggle"), TEXT("Flashlight on/off"),
    FConsoleCommandWithWorldDelegate::CreateStatic([](UWorld* W) { if (UDiveGearComponent* G = FindGear(W)) G->ToggleTorch(); }));
static FAutoConsoleCommandWithWorldAndArgs GInvGive(TEXT("Inv.Give"), TEXT("Inv.Give FlareGun|Fins|Scooter|AirTank (free)"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
    {
        if (UDiveGearComponent* G = FindGear(W)) G->GiveItem(FName(Args.Num() ? *Args[0] : TEXT("FlareGun")));
    }));
static FAutoConsoleCommandWithWorldAndArgs GInvDrop(TEXT("Inv.Drop"), TEXT("Inv.Drop <slot>"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
    {
        if (UDiveGearComponent* G = FindGear(W)) G->DropSlot(Args.Num() ? FCString::Atoi(*Args[0]) : 0);
    }));
static FAutoConsoleCommandWithWorldAndArgs GInvFire(TEXT("Inv.Fire"), TEXT("Inv.Fire <slot>: use the item in a slot"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
    {
        if (UDiveGearComponent* G = FindGear(W)) G->UseSlot(Args.Num() ? FCString::Atoi(*Args[0]) : 0);
    }));

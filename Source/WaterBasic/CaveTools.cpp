#include "CaveTools.h"
#include "CaveContent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
    UStaticMeshComponent* Shape(AActor* Owner, USceneComponent* Parent, const TCHAR* MeshPath, const TCHAR* MaterialPath, const FLinearColor& Color,
                                const FVector& At, const FRotator& Rot, const FVector& Scale)
    {
        UStaticMeshComponent* P = NewObject<UStaticMeshComponent>(Owner);
        P->SetupAttachment(Parent);
        P->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, MeshPath));
        P->SetRelativeLocation(At);
        P->SetRelativeRotation(Rot);
        P->SetRelativeScale3D(Scale);
        P->SetCollisionProfileName(TEXT("NoCollision"));
        P->SetCastShadow(false);
        P->RegisterComponent();
        if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, MaterialPath))
        {
            UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(M, P);
            MID->SetVectorParameterValue(TEXT("Color"), Color);
            P->SetMaterial(0, MID);
        }
        return P;
    }
    const TCHAR* GlowMat = TEXT("/Game/Materials/M_FlareGlow.M_FlareGlow");
    const TCHAR* HaloMat = TEXT("/Game/Materials/M_FlareHalo.M_FlareHalo");
}

// ---------------------------------------------------------------- glow stick
AGlowStick::AGlowStick()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AGlowStick::BeginPlay()
{
    Super::BeginPlay();
    Tube = Shape(this, RootComponent, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), GlowMat, FLinearColor(0.6f, 5.f, 0.8f),
                 FVector::ZeroVector, FRotator(90.f, 0.f, 0.f), FVector(0.016f, 0.016f, 0.14f));      // 1.6 x 14 cm
    Halo = Shape(this, RootComponent, TEXT("/Engine/BasicShapes/Sphere.Sphere"), HaloMat, FLinearColor(0.15f, 1.2f, 0.2f),
                 FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.5f));
}

float AGlowStick::GetPower() const
{
    return FMath::Clamp((BurnSeconds - Age) / 25.f, 0.f, 1.f) * FMath::Min(1.f, Age * 2.f + 0.3f);
}

void AGlowStick::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;
    if (Age >= BurnSeconds) { Destroy(); return; }
    const float P = GetPower();
    Halo->SetRelativeScale3D(FVector(0.45f * P + 0.05f));
    if (bResting) return;

    Drift *= FMath::Exp(-2.2f * DeltaSeconds);
    Drift.Z -= 18.f * DeltaSeconds;            // sinks slowly
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(GlowStick), false, this);
    if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0)) Params.AddIgnoredActor(Pawn);
    const FVector From = GetActorLocation();
    const FVector To = From + Drift * DeltaSeconds;
    if (GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(3.f), Params))
    {
        SetActorLocation(Hit.Location + Hit.Normal * 2.f);
        bResting = true;
    }
    else
    {
        SetActorLocation(To);
        AddActorLocalRotation(FRotator(0.f, 90.f * DeltaSeconds, 140.f * DeltaSeconds));
    }
}

// ---------------------------------------------------------------- harpoon bolt
AHarpoonShot::AHarpoonShot()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AHarpoonShot::Launch(const FVector& Direction, float Speed)
{
    Velocity = Direction.GetSafeNormal() * Speed;
    SetActorRotation(Direction.Rotation());
    const FLinearColor Steel(0.12f, 0.13f, 0.15f);
    Shape(this, RootComponent, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), Steel,
          FVector(-30.f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.008f, 0.008f, 0.9f));          // 90 cm shaft
    Shape(this, RootComponent, TEXT("/Engine/BasicShapes/Cone.Cone"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), FLinearColor(0.7f, 0.7f, 0.75f),
          FVector(17.f, 0.f, 0.f), FRotator(-90.f, 0.f, 0.f), FVector(0.03f, 0.03f, 0.1f));            // barbed tip
}

void AHarpoonShot::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;
    if (bStuck) { if (Age > 5.f) Destroy(); return; }
    if (Age > 2.2f) { Destroy(); return; }

    const FVector From = GetActorLocation();
    const FVector To = From + Velocity * DeltaSeconds;
    Velocity.Z -= 25.f * DeltaSeconds;
    Velocity *= FMath::Exp(-0.25f * DeltaSeconds);

    // Creatures: the nearest one the bolt's path passes through
    ACaveCreature* Best = nullptr;
    float BestT = 2.f;
    const FVector Seg = To - From;
    for (TActorIterator<ACaveCreature> It(GetWorld()); It; ++It)
    {
        ACaveCreature* C = *It;
        if (!C->CanBeSpeared()) continue;
        const float T = FMath::Clamp(FVector::DotProduct(C->GetActorLocation() - From, Seg) / FMath::Max(Seg.SizeSquared(), 1.f), 0.f, 1.f);
        if (FVector::DistSquared(From + Seg * T, C->GetActorLocation()) < FMath::Square(C->SpearRadius()) && T < BestT) { BestT = T; Best = C; }
    }

    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(Harpoon), false, this);
    if (APawn* P = UGameplayStatics::GetPlayerPawn(this, 0)) Params.AddIgnoredActor(P);
    const bool bRock = GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params);
    if (Best && (!bRock || FVector::Dist(From, Hit.Location) > BestT * Seg.Size()))
    {
        Best->Spear(Velocity.GetSafeNormal());
        Destroy();
        return;
    }
    if (bRock)
    {
        SetActorLocation(Hit.Location - Velocity.GetSafeNormal() * 25.f);
        bStuck = true;
        Age = 0.f;
        return;
    }
    SetActorLocation(To);
    SetActorRotation(Velocity.Rotation());
}

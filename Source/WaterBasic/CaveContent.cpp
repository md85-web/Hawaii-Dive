#include "CaveContent.h"
#include "BreathSubsystem.h"
#include "DiveGear.h"
#include "PhotoJournalSubsystem.h"
#include "SwimMovementComponent.h"
#include "VRSwimPawn.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "MotionControllerComponent.h"

ACaveProp::ACaveProp()
{
    PrimaryActorTick.bCanEverTick = true;
    Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
    Mesh->SetMobility(EComponentMobility::Movable);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCastShadow(false);
    RootComponent = Mesh;
}

void ACaveProp::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (NoteTime > 0.f && Note)
    {
        NoteTime -= DeltaSeconds;
        Note->SetWorldRotation((Head() - Note->GetComponentLocation()).Rotation());
        if (NoteTime <= 0.f) Note->SetVisibility(false);
    }
    if (RumbleTime > 0.f)
    {
        RumbleTime -= DeltaSeconds;
        if (RumbleTime <= 0.f) Rumble(0.f, 0.f);
    }
}

AVRSwimPawn* ACaveProp::Diver() const
{
    return Cast<AVRSwimPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
}

FVector ACaveProp::Head() const
{
    const AVRSwimPawn* P = Diver();
    return P && P->Camera ? P->Camera->GetComponentLocation() : FVector(1.e8f);
}

bool ACaveProp::LitByTorch(const FVector& Where, float Range) const
{
    const AVRSwimPawn* P = Diver();
    FVector From, Dir;
    if (!P || !P->Gear || !P->Gear->GetTorchBeam(From, Dir)) return false;
    const FVector To = Where - From;
    return To.SizeSquared() < FMath::Square(Range) && FVector::DotProduct(To.GetSafeNormal(), Dir) > 0.96f;
}

bool ACaveProp::FlareNear(const FVector& Where, float Range) const
{
    for (TActorIterator<AFlareShot> It(GetWorld()); It; ++It)
    {
        if (It->GetPower() > 0.1f && FVector::DistSquared(It->GetActorLocation(), Where) < FMath::Square(Range)) return true;
    }
    return false;
}

bool ACaveProp::Sees(const FVector& From, const FVector& To) const
{
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CaveSee), false, this);
    Params.AddIgnoredActor(Diver());
    FHitResult Hit;
    return !GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params);
}

void ACaveProp::Rumble(float Strength, float Seconds)
{
    const AVRSwimPawn* P = Diver();
    if (APlayerController* PC = P ? Cast<APlayerController>(P->GetController()) : nullptr)
    {
        PC->SetHapticsByValue(0.5f, Strength, EControllerHand::Left);
        PC->SetHapticsByValue(0.5f, Strength, EControllerHand::Right);
    }
    RumbleTime = Seconds;
}

void ACaveProp::Say(const FString& Text, const FColor& Color, const FVector& Where, float Seconds)
{
    if (!Note)
    {
        Note = NewObject<UTextRenderComponent>(this);
        Note->SetUsingAbsoluteLocation(true);
        Note->SetUsingAbsoluteRotation(true);
        Note->SetUsingAbsoluteScale(true);
        Note->SetupAttachment(RootComponent);
        Note->SetHorizontalAlignment(EHTA_Center);
        Note->SetWorldSize(5.f);
        Note->RegisterComponent();
    }
    Note->SetText(FText::FromString(Text));
    Note->SetTextRenderColor(Color);
    Note->SetWorldLocation(Where);
    Note->SetVisibility(true);
    NoteTime = Seconds;
}

void ACaveProp::HurtAir(float Seconds, const FString& Cause)
{
    if (UBreathSubsystem* B = GetWorld()->GetSubsystem<UBreathSubsystem>()) { B->Drain(Seconds, Cause); B->Hurt(Seconds * 1.5f, Cause); }
    Rumble(0.9f, 0.35f);
}

// ---------------------------------------------------------------- treasure

void ACaveTreasure::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    AVRSwimPawn* P = Diver();
    if (bTaken || !P) return;
    const FVector Here = GetActorLocation() + FVector(0, 0, 15);
    if (FVector::DistSquared(Here, Head()) > FMath::Square(250.f)) { SetActorTickInterval(0.25f); return; }
    SetActorTickInterval(0.f);

    // Reach out and touch it (a head bump counts too)
    auto Touches = [&Here](const USceneComponent* C, float R) { return C && FVector::DistSquared(C->GetComponentLocation(), Here) < R * R; };
    if (!Touches(P->LeftController, 45.f) && !Touches(P->RightController, 45.f) && !Touches(P->Camera, 70.f)) return;

    bTaken = true;
    Mesh->SetVisibility(false);
    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this)) J->AddBonus(Points, Label);
    Say(FString::Printf(TEXT("+%d\n%s"), Points, *Label), FColor(255, 215, 110), Here + FVector(0, 0, 20), 2.5f);
    Rumble(0.4f, 0.15f);
}

// ---------------------------------------------------------------- traps

void ACaveTrap::BeginPlay()
{
    Super::BeginPlay();
    Floor = GetActorLocation();
    if (Kind == ECaveTrapKind::Rockfall)
    {
        // Loose rock hangs under the ceiling until someone swims beneath it
        FHitResult Hit;
        const FCollisionQueryParams Params(SCENE_QUERY_STAT(CaveRock), false, this);
        const bool bRoof = GetWorld()->LineTraceSingleByChannel(Hit, Floor + FVector(0, 0, 30), Floor + FVector(0, 0, 600), ECC_Visibility, Params);
        SetActorLocation(bRoof ? Hit.ImpactPoint - FVector(0, 0, 25) : Floor + FVector(0, 0, 450));
    }
}

void ACaveTrap::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Diver() || FVector::DistSquared(Floor, Head()) > FMath::Square(1200.f)) { SetActorTickInterval(0.3f); return; }
    SetActorTickInterval(0.f);
    if (Kind == ECaveTrapKind::Rockfall) TickRockfall(DeltaSeconds);
    else if (Kind == ECaveTrapKind::Silt) TickSilt(DeltaSeconds);
    else TickSnag(DeltaSeconds);
}

void ACaveTrap::TickRockfall(float DeltaSeconds)
{
    const FVector Eyes = Head();
    const FVector At = GetActorLocation();
    if (Stage == 0)
    {
        if (FVector::Dist2D(Eyes, At) < 140.f && Eyes.Z < At.Z && Eyes.Z > Floor.Z - 30.f)
        {
            Stage = 1;
            Timer = 0.6f;      // pebbles first: time to get clear
            Rumble(0.5f, 0.5f);
        }
    }
    else if (Stage == 1)
    {
        Timer -= DeltaSeconds;
        if (Timer > 0.f) return;
        Speed = FMath::Min(Speed + 500.f * DeltaSeconds, 350.f);
        FVector Next = At - FVector(0, 0, Speed * DeltaSeconds);
        if (Next.Z <= Floor.Z + 20.f) { Next.Z = Floor.Z + 20.f; Stage = 2; }
        SetActorLocation(Next);
        if (!bHit && FVector::DistSquared(Next, Eyes) < FMath::Square(80.f)) { bHit = true; HurtAir(15.f, TEXT("Rockfall")); }
    }
}

void ACaveTrap::TickSilt(float DeltaSeconds)
{
    const AVRSwimPawn* P = Diver();
    APlayerController* PC = P ? Cast<APlayerController>(P->GetController()) : nullptr;
    APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager : nullptr;
    const FLinearColor Murk(0.09f, 0.065f, 0.035f);
    if (Stage == 0)
    {
        // Only kicking hard stirs it up: creep over it and nothing happens
        if (Cam && P->Swim && P->Swim->Velocity.Size() > 70.f && FVector::DistSquared(Head(), Floor) < FMath::Square(220.f))
        {
            Stage = 1;
            Timer = 7.f;
            Cam->StartCameraFade(0.f, 0.94f, 1.2f, Murk, false, true);
            Say(TEXT("SILT OUT\nmove slowly"), FColor(220, 200, 160), Head() + P->Camera->GetForwardVector() * 60.f, 2.5f);
        }
    }
    else if (Stage == 1)
    {
        Timer -= DeltaSeconds;
        if (Timer <= 0.f && Cam) { Stage = 2; Cam->StartCameraFade(0.94f, 0.f, 4.f, Murk, false, false); }
    }
}

void ACaveTrap::TickSnag(float DeltaSeconds)
{
    AVRSwimPawn* P = Diver();
    if (!P || !P->Swim || Stage == 2) return;
    const FVector Eyes = Head();
    const FVector Hold = Floor + FVector(0, 0, 60);
    const FVector Hands[2] = { P->LeftController->GetComponentLocation() - Eyes, P->RightController->GetComponentLocation() - Eyes };
    if (Stage == 0)
    {
        if (FVector::DistSquared(Eyes, Hold) < FMath::Square(110.f))
        {
            Stage = 1;
            Timer = 0.f;
            Struggle = 0.f;
            LastHands[0] = Hands[0];
            LastHands[1] = Hands[1];
            Rumble(0.8f, 0.4f);
            Say(TEXT("SNAGGED\nthrash your arms"), FColor(255, 150, 90), Eyes + P->Camera->GetForwardVector() * 60.f, 4.f);
        }
        return;
    }

    Timer += DeltaSeconds;
    for (int32 i = 0; i < 2; ++i)
    {
        Struggle += FMath::Min(FVector::Dist(Hands[i], LastHands[i]), 25.f);
        LastHands[i] = Hands[i];
    }
    P->Swim->Velocity *= FMath::Exp(-14.f * DeltaSeconds);
    const FVector Pull = Hold - Eyes;
    if (Pull.Size() > 60.f) P->AddActorWorldOffset(Pull * FMath::Min(1.f, 2.f * DeltaSeconds), false);
    if (UBreathSubsystem* B = GetWorld()->GetSubsystem<UBreathSubsystem>()) B->Drain(DeltaSeconds, TEXT("Snagged"));   // panic costs air
    if (Struggle > 900.f || Timer > 10.f)
    {
        Stage = 2;
        Say(TEXT("free"), FColor(160, 255, 190), Eyes + P->Camera->GetForwardVector() * 60.f, 1.5f);
    }
}

// ---------------------------------------------------------------- creatures

void ACaveCreature::BeginPlay()
{
    Super::BeginPlay();
    Home = GetActorLocation();
    Age = FMath::FRandRange(0.f, 20.f);
    Out = Out.GetSafeNormal();
    if (Kind == ECaveCreatureKind::Eel)
    {
        Home += Out * 12.f;
        SetActorLocationAndRotation(Home, Out.Rotation());
    }
    else if (Kind == ECaveCreatureKind::Lurker)
    {
        Mesh->SetVisibility(false);
    }
}

bool ACaveCreature::CanBeSpeared() const
{
    return !bDead && Mesh && Mesh->IsVisible();     // a lurker that has not shown itself yet can not be hit
}

float ACaveCreature::SpearRadius() const
{
    return Kind == ECaveCreatureKind::Boss ? HitRadius : Kind == ECaveCreatureKind::Stalker ? 85.f : Kind == ECaveCreatureKind::Lurker ? 70.f : 60.f;
}

void ACaveCreature::Spear(const FVector& Direction)
{
    if (bDead) return;
    Rumble(0.5f, 0.15f);
    if (--Health > 0)
    {
        State = 2;     // hurt: it backs off
        Timer = 4.f;
        SetActorLocation(GetActorLocation() + Direction * 25.f);
        return;
    }
    bDead = true;
    const FString Name = Kind == ECaveCreatureKind::Boss ? BossName + TEXT(" defeated") : Kind == ECaveCreatureKind::Eel ? TEXT("Cave eel") : Kind == ECaveCreatureKind::Stalker ? TEXT("Stalker") : TEXT("Lurker");
    if (UPhotoJournalSubsystem* J = UPhotoJournalSubsystem::Get(this)) J->AddBonus(Points, Name);
    Say(FString::Printf(TEXT("+%d\n%s"), Points, *Name), FColor(255, 120, 90), GetActorLocation() + FVector(0, 0, 30), 2.8f);
    Velocity = Direction * 120.f;
    SetLifeSpan(3.f);
}

void ACaveCreature::Face(const FVector& Direction, float DeltaSeconds, float Rate)
{
    if (Direction.IsNearlyZero()) return;
    SetActorRotation(FMath::RInterpTo(GetActorRotation(), Direction.Rotation(), DeltaSeconds, Rate));
}

void ACaveCreature::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bDead)
    {
        // killed: drifts off and sinks, shrinking away
        Velocity *= FMath::Exp(-2.f * DeltaSeconds);
        SetActorLocation(GetActorLocation() + (Velocity + FVector(0, 0, -40.f)) * DeltaSeconds);
        SetActorScale3D(GetActorScale3D() * FMath::Exp(-0.5f * DeltaSeconds));
        return;
    }
    if (!Diver()) return;
    const FVector Eyes = Head();
    if (FVector::DistSquared(Home, Eyes) > FMath::Square(Kind == ECaveCreatureKind::Boss ? 6000.f : 2500.f)) { SetActorTickInterval(0.3f); return; }    // far away: asleep, checked a few times a second
    SetActorTickInterval(0.f);
    Age += DeltaSeconds;
    if (Kind == ECaveCreatureKind::Eel) TickEel(DeltaSeconds, Eyes);
    else if (Kind == ECaveCreatureKind::Stalker) TickStalker(DeltaSeconds, Eyes);
    else if (Kind == ECaveCreatureKind::Boss) TickBoss(DeltaSeconds, Eyes);
    else TickLurker(DeltaSeconds, Eyes);
}

// 0 watching, 1 lunging, 2 pulling back
void ACaveCreature::TickEel(float DeltaSeconds, const FVector& Eyes)
{
    FVector At = GetActorLocation();
    Lit = LitByTorch(At, 600.f) ? Lit + DeltaSeconds : 0.f;
    const bool bScared = Lit > 0.8f || FlareNear(Home, 700.f);
    Timer = FMath::Max(0.f, Timer - DeltaSeconds);
    if (bScared && State != 2) { State = 2; Timer = 5.f; }

    if (State == 0)
    {
        const float Dist = FVector::Dist(Eyes, Home);
        if (Dist < 800.f) Face((Eyes - At).GetSafeNormal() * 0.6f + Out, DeltaSeconds, 3.f);
        SetActorLocation(FMath::VInterpTo(At, Home + Out * (6.f * FMath::Sin(Age * 1.3f)), DeltaSeconds, 2.f));
        if (Dist < 330.f && Timer <= 0.f && Sees(Home + Out * 40.f, Eyes)) { State = 1; Rumble(0.3f, 0.2f); }
    }
    else if (State == 1)
    {
        const FVector To = Eyes - At;
        At += To.GetSafeNormal() * 450.f * DeltaSeconds;
        SetActorLocation(At);
        Face(To, DeltaSeconds, 14.f);
        if (FVector::DistSquared(At, Eyes) < FMath::Square(45.f)) { HurtAir(10.f, TEXT("Eel")); State = 2; Timer = 6.f; }
        else if (FVector::DistSquared(At, Home) > FMath::Square(260.f)) { State = 2; Timer = 4.f; }
    }
    else
    {
        const FVector Hide = bScared ? Home - Out * 70.f : Home;
        SetActorLocation(FMath::VInterpConstantTo(At, Hide, DeltaSeconds, 200.f));
        if (!bScared && Timer <= 0.f) State = 0;
    }
}

// 0 circling, 1 closing in, 2 fleeing
void ACaveCreature::TickStalker(float DeltaSeconds, const FVector& Eyes)
{
    const FVector At = GetActorLocation();
    const float Dist = FVector::Dist(At, Eyes);
    Lit = LitByTorch(At, 900.f) ? Lit + DeltaSeconds : FMath::Max(0.f, Lit - DeltaSeconds);
    Timer = FMath::Max(0.f, Timer - DeltaSeconds);
    if (State != 2 && (Lit > 1.2f || FlareNear(At, 800.f))) { State = 2; Timer = 4.f; }
    if (FVector::DistSquared(At, Home) > FMath::Square(1400.f)) { State = 0; Timer = 3.f; }

    FVector Goal = Home + FVector(FMath::Cos(Age * 0.4f) * 220.f, FMath::Sin(Age * 0.4f) * 220.f, FMath::Sin(Age * 0.9f) * 50.f);
    float Speed = 100.f;
    if (State == 2)
    {
        Goal = At + (At - Eyes).GetSafeNormal() * 300.f;
        Speed = 320.f;
        if (Timer <= 0.f) { State = 0; Lit = 0.f; Timer = 3.f; }
    }
    else if (Timer <= 0.f && Dist < 900.f && (State == 1 || Sees(At, Eyes)))
    {
        State = 1;
        Goal = Eyes;
        Speed = Dist < 380.f ? 340.f : 130.f;
        if (Dist < 55.f) { HurtAir(8.f, TEXT("Stalker")); State = 2; Timer = 3.f; }
        else if (Dist > 1100.f) State = 0;
    }

    FVector Dir = (Goal - At).GetSafeNormal();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CaveSteer), false, this);
    Params.AddIgnoredActor(Diver());
    FHitResult Hit;
    if (GetWorld()->LineTraceSingleByChannel(Hit, At, At + Dir * 90.f, ECC_Visibility, Params))
    {
        Dir = (FVector::VectorPlaneProject(Dir, Hit.ImpactNormal) + Hit.ImpactNormal * 0.8f).GetSafeNormal();
    }
    Face(Dir + GetActorRightVector() * 0.25f * FMath::Sin(Age * 7.f), DeltaSeconds, 4.f);     // tail beat
    SetActorLocation(At + Dir * Speed * DeltaSeconds);
}

// A boss of a big chamber: circles its room, charges when it sees you, bites hard and backs off. Light and flares
// make it flinch, a harpoon hit makes it pull back, and it takes many hits. 0 patrol, 1 charge, 2 retreat
void ACaveCreature::TickBoss(float DeltaSeconds, const FVector& Eyes)
{
    const FVector At = GetActorLocation();
    const float Dist = FVector::Dist(At, Eyes);
    Timer = FMath::Max(0.f, Timer - DeltaSeconds);
    Lit = LitByTorch(At, 2600.f) ? Lit + DeltaSeconds : FMath::Max(0.f, Lit - DeltaSeconds * 2.f);
    if (State != 2 && (Lit > 2.5f || FlareNear(At, 900.f))) { State = 2; Timer = 4.f; Lit = 0.f; }

    FVector Goal = Home + FVector(FMath::Cos(Age * 0.18f) * PatrolRadius, FMath::Sin(Age * 0.18f) * PatrolRadius * 0.8f, FMath::Sin(Age * 0.31f) * PatrolRadius * 0.25f);
    float Speed = 260.f;
    if (State == 2)
    {
        Goal = Home;
        Speed = 420.f;
        if (Timer <= 0.f) { State = 0; Timer = 2.f; }
    }
    else if (Timer <= 0.f && Dist < PatrolRadius * 2.f && (State == 1 || Sees(At, Eyes)) && FVector::DistSquared(Home, Eyes) < FMath::Square(PatrolRadius * 2.6f))
    {
        State = 1;
        Goal = Eyes;
        Speed = 640.f;
        if (Dist < HitRadius * 0.7f)
        {
            HurtAir(25.f, BossName);
            Rumble(1.f, 0.6f);
            State = 2; Timer = 5.f;
        }
    }
    else if (State == 1) { State = 0; Timer = 2.f; }

    FVector Dir = (Goal - At).GetSafeNormal();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CaveBoss), false, this);
    Params.AddIgnoredActor(Diver());
    FHitResult Hit;
    if (GetWorld()->LineTraceSingleByChannel(Hit, At, At + Dir * 350.f, ECC_Visibility, Params))
    {
        Dir = (FVector::VectorPlaneProject(Dir, Hit.ImpactNormal) + Hit.ImpactNormal * 0.8f).GetSafeNormal();
    }
    Face(Dir, DeltaSeconds, 2.f);
    SetActorLocation(At + Dir * Speed * DeltaSeconds);
}

// A shape at the edge of the light that is gone when you go to look. 0 hidden, 1 watching, 2 darting off
void ACaveCreature::TickLurker(float DeltaSeconds, const FVector& Eyes)
{
    const AVRSwimPawn* P = Diver();
    const FVector At = GetActorLocation();
    const float Dist = FVector::Dist(At, Eyes);
    if (State == 0)
    {
        if (Dist > 500.f && Dist < 1300.f && FVector::DotProduct((At - Eyes).GetSafeNormal(), P->Camera->GetForwardVector()) > 0.8f && Sees(At, Eyes))
        {
            State = 1;
            Mesh->SetVisibility(true);
            SetActorRotation((Eyes - At).Rotation());
        }
    }
    else if (State == 1)
    {
        Face(Eyes - At, DeltaSeconds, 2.f);
        SetActorLocation(Home + FVector(0, 0, 8.f * FMath::Sin(Age * 1.1f)));
        Lit = LitByTorch(At, 1200.f) ? Lit + DeltaSeconds : 0.f;
        if (Dist < 420.f || Lit > 0.7f) { State = 2; Timer = 0.6f; }
    }
    else
    {
        Timer -= DeltaSeconds;
        const FVector Away = (At - Eyes).GetSafeNormal();
        SetActorLocation(At + Away * 700.f * DeltaSeconds);
        Face(Away, DeltaSeconds, 12.f);
        if (Timer <= 0.f) Destroy();
    }
}

#include "VRSwimPawn.h"
#include "HandMotionTracker.h"
#include "StrokeDetector.h"
#include "SwimMovementComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "MotionControllerComponent.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"
#include "SwimDebug.h"
#include "VRComfortComponent.h"
#include "WaterSoundscape.h"
#include "PhotoCamera.h"
#include "PhotoCameraComponent.h"
#include "DiveWristDisplay.h"
#include "DiveMenu.h"
#include "Engine/World.h"
#include "InputActionValue.h"

DEFINE_LOG_CATEGORY_STATIC(LogVRSwimPawn, Log, All);

AVRSwimPawn::AVRSwimPawn()
{
    PrimaryActorTick.bCanEverTick = true;

    // Root is the tracking origin. It is NOT the player's head.
    VROrigin = CreateDefaultSubobject<USceneComponent>(TEXT("VROrigin"));
    SetRootComponent(VROrigin);

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(VROrigin);
    Camera->bUsePawnControlRotation = false;   // the headset drives the camera

    LeftController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftController"));
    LeftController->SetupAttachment(VROrigin);
    LeftController->SetTrackingMotionSource(FName(TEXT("Left")));

    RightController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightController"));
    RightController->SetupAttachment(VROrigin);
    RightController->SetTrackingMotionSource(FName(TEXT("Right")));

    LeftAim = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftAim"));
    LeftAim->SetupAttachment(VROrigin);
    LeftAim->SetTrackingMotionSource(FName(TEXT("LeftAim")));

    RightAim = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightAim"));
    RightAim->SetupAttachment(VROrigin);
    RightAim->SetTrackingMotionSource(FName(TEXT("RightAim")));

    // Simple placeholder hands: a 10 cm sphere on each controller
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereAsset(
        TEXT("/Engine/BasicShapes/Sphere.Sphere"));

    LeftHandMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftHandMesh"));
    LeftHandMesh->SetupAttachment(LeftController);
    LeftHandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    LeftHandMesh->SetWorldScale3D(FVector(0.1f));

    RightHandMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightHandMesh"));
    RightHandMesh->SetupAttachment(RightController);
    RightHandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RightHandMesh->SetWorldScale3D(FVector(0.1f));

    if (SphereAsset.Succeeded())
    {
        LeftHandMesh->SetStaticMesh(SphereAsset.Object);
        RightHandMesh->SetStaticMesh(SphereAsset.Object);
    }

    // EX 10 + EX 11 components (not attached to anything; they just tick)
    LeftTracker = CreateDefaultSubobject<UHandMotionTracker>(TEXT("LeftTracker"));
    RightTracker = CreateDefaultSubobject<UHandMotionTracker>(TEXT("RightTracker"));
    StrokeDetector = CreateDefaultSubobject<UStrokeDetector>(TEXT("StrokeDetector"));

    // EX 12: the real swim movement (replaces the temporary drag movement)
    Swim = CreateDefaultSubobject<USwimMovementComponent>(TEXT("Swim"));
    Swim->bSurfaceUsesWaterDrag = true;   // surface paddling shouldn't coast like it's in the air
    
    // EX 13: comfort (vignette + snap turn)
    Comfort = CreateDefaultSubobject<UVRComfortComponent>(TEXT("Comfort"));
    Soundscape = CreateDefaultSubobject<UWaterSoundscape>(TEXT("Soundscape"));

    // Photo hunt: chest strap. Attached to the tracking origin and moved under the headset every
    // frame (UpdateCameraHolster). The camera itself is a separate actor spawned in BeginPlay.
    CameraHolster = CreateDefaultSubobject<USceneComponent>(TEXT("CameraHolster"));
    CameraHolster->SetupAttachment(VROrigin);

    PhotoCameraClass = APhotoCamera::StaticClass();

    // EX 18: wrist readout. Above the back of the left hand, tilted toward the eyes; the text faces
    // back along the arm (-X), toward you when you raise your wrist.
    WristDisplay = CreateDefaultSubobject<UDiveWristDisplay>(TEXT("WristDisplay"));
    WristDisplay->SetupAttachment(LeftController);
    WristDisplay->SetRelativeLocation(FVector(-6.f, 0.f, 6.f));
    WristDisplay->SetRelativeRotation(FRotator(45.f, 180.f, 0.f));

    // Menu (left controller menu button)
    static ConstructorHelpers::FObjectFinder<UInputAction> MenuActionAsset(TEXT("/Game/Game/InputActions/IA_Menu.IA_Menu"));
    if (MenuActionAsset.Succeeded()) MenuAction = MenuActionAsset.Object;
    static ConstructorHelpers::FObjectFinder<UInputAction> MoveActionAsset(TEXT("/Game/Game/InputActions/IA_Move.IA_Move"));
    if (MoveActionAsset.Succeeded()) MoveAction = MoveActionAsset.Object;
    MenuClass = ADiveMenu::StaticClass();
}

void AVRSwimPawn::BeginPlay()
{
    Super::BeginPlay();

    // Floor-relative tracking: the origin sits on the floor and the head is at real eye height
    UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::Stage);

    // Tell each tracker which hand to follow and which space to measure in
    LeftTracker->Initialize(LeftController, VROrigin);
    RightTracker->Initialize(RightController, VROrigin);

    // Tell the detector where to read hand velocities, and listen for its strokes
    StrokeDetector->Initialize(LeftTracker, RightTracker);
    StrokeDetector->OnStroke.AddDynamic(this, &AVRSwimPawn::HandleStroke);

    // The water tests follow the head sideways (fixed height above the floor)
    Swim->SetWaterProbe(Camera);
    Comfort->Initialize(Swim, Camera, VROrigin);

    // Spawn the camera and clip it to the chest strap
    UpdateCameraHolster();
    if (PhotoCameraClass)
    {
        // Deferred, so the settings are in place before the camera's BeginPlay builds its viewfinder
        const FTransform SpawnTransform = CameraHolster->GetComponentTransform();
        PhotoCamera = GetWorld()->SpawnActorDeferred<APhotoCamera>(PhotoCameraClass, SpawnTransform, this, nullptr,
                                                                   ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (PhotoCamera)
        {
            if (PhotoCameraSettings && PhotoCamera->Lens)
            {
                PhotoCamera->Lens->SetSettings(PhotoCameraSettings);
            }
            PhotoCamera->FinishSpawning(SpawnTransform);
            PhotoCamera->SetHolster(CameraHolster);
            PhotoCamera->Holster();
        }
    }

    UE_LOG(LogVRSwimPawn, Log, TEXT("BeginPlay: %s"), *GetName());
}

void AVRSwimPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    // The camera is its own actor; don't leave it floating in the level without its swimmer
    if (PhotoCamera)
    {
        PhotoCamera->Destroy();
        PhotoCamera = nullptr;
    }
    if (ADiveMenu* Menu = ActiveMenu.Get())
    {
        Menu->Destroy();
    }
    Super::EndPlay(EndPlayReason);
}

UMotionControllerComponent* AVRSwimPawn::GetHand(EHandSide Side) const
{
    return Side == EHandSide::Left ? LeftController.Get() : RightController.Get();
}

UMotionControllerComponent* AVRSwimPawn::GetAim(EHandSide Side) const
{
    return Side == EHandSide::Left ? LeftAim.Get() : RightAim.Get();
}

void AVRSwimPawn::UpdateCameraHolster()
{
    if (!CameraHolster || !Camera) return;

    // Only the head's yaw: looking down at the camera must not swing the strap away from your hand
    const FRotator Yaw(0.f, Camera->GetComponentRotation().Yaw, 0.f);
    CameraHolster->SetWorldLocationAndRotation(
        Camera->GetComponentLocation() + Yaw.RotateVector(HolsterChestOffset), Yaw);
}

EControllerHand AVRSwimPawn::ToControllerHand(EHandSide Side)
{
    return Side == EHandSide::Left ? EControllerHand::Left : EControllerHand::Right;
}

void AVRSwimPawn::PawnClientRestart()
{
    Super::PawnClientRestart();

    // Add the input mapping context once the pawn is possessed
    if (const APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        if (const ULocalPlayer* LocalPlayer = PC->GetLocalPlayer())
        {
            if (UEnhancedInputLocalPlayerSubsystem* Input =
                    LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
            {
                if (DefaultMappingContext)
                {
                    Input->AddMappingContext(DefaultMappingContext, 0);
                }
                else
                {
                    UE_LOG(LogVRSwimPawn, Warning, TEXT("DefaultMappingContext is not set"));
                }
            }
        }
    }
}

void AVRSwimPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    if (UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent))
    {
        // Same three handlers for both hands; the extra argument says which hand fired.
        // Released matters too: the stroke detector needs to know when a grip is let go.
        const auto BindHand = [this, Input](UInputAction* Grip, UInputAction* Trigger, EHandSide Side)
        {
            if (Grip)
            {
                Input->BindAction(Grip, ETriggerEvent::Started,   this, &AVRSwimPawn::OnGrip,         Side);
                Input->BindAction(Grip, ETriggerEvent::Completed, this, &AVRSwimPawn::OnGripReleased, Side);
            }
            if (Trigger)
            {
                Input->BindAction(Trigger, ETriggerEvent::Started, this, &AVRSwimPawn::OnTrigger, Side);
            }
        };
        BindHand(LeftGripAction,  LeftTriggerAction,  EHandSide::Left);
        BindHand(RightGripAction, RightTriggerAction, EHandSide::Right);

        if (SnapTurnAction)
        {
            Input->BindAction(SnapTurnAction, ETriggerEvent::Triggered, this, &AVRSwimPawn::OnSnapTurn);
            Input->BindAction(SnapTurnAction, ETriggerEvent::Completed, this, &AVRSwimPawn::OnSnapTurnReleased);
        }

        if (MenuAction)
        {
            Input->BindAction(MenuAction, ETriggerEvent::Started, this, &AVRSwimPawn::OnMenu);
        }
        if (MoveAction)
        {
            Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AVRSwimPawn::OnMove);
            Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &AVRSwimPawn::OnMoveReleased);
        }
    }
    else
    {
        UE_LOG(LogVRSwimPawn, Warning,
               TEXT("Input component is not an EnhancedInputComponent. Set Project Settings > Input > Default Classes."));
    }
}

void AVRSwimPawn::Announce(const TCHAR* Message, const FColor& Color) const
{
    SwimDebug::Screen(SwimDebug::MsgKey::Any, Color, Message, 1.5f);
    UE_LOG(LogVRSwimPawn, Log, TEXT("%s"), Message);
}

void AVRSwimPawn::OnGrip(EHandSide Side)
{
    const bool bLeft = (Side == EHandSide::Left);
    HapticTick(ToControllerHand(Side));

    // Grip near the camera grabs it. That hand then holds the camera instead of swimming.
    UMotionControllerComponent* Hand = GetHand(Side);
    if (PhotoCamera && PhotoCamera->CanBeGrabbedBy(Hand))
    {
        PhotoCamera->Grab(Hand, ToControllerHand(Side), GetAim(Side));
        StrokeDetector->SetHandBusy(Side, true);
        Announce(bLeft ? TEXT("Left hand: camera") : TEXT("Right hand: camera"), FColor::Green);
        return;
    }

    Announce(bLeft ? TEXT("Left Grip") : TEXT("Right Grip"), FColor::Cyan);
    StrokeDetector->SetHandGripped(Side, true);
}

void AVRSwimPawn::OnGripReleased(EHandSide Side)
{
    // Letting go of the camera: it clips back onto the strap if it's near it, otherwise floats
    if (PhotoCamera && PhotoCamera->IsHeldBy(GetHand(Side)))
    {
        PhotoCamera->Release();
        StrokeDetector->SetHandBusy(Side, false);
        return;
    }
    StrokeDetector->SetHandGripped(Side, false);
}

void AVRSwimPawn::OnTrigger(EHandSide Side)
{
    // The trigger of the hand holding the camera is the shutter. The camera does its own text and haptics.
    if (PhotoCamera && PhotoCamera->IsHeldBy(GetHand(Side)))
    {
        PhotoCamera->TakePhoto();
        return;
    }
    // Left trigger (not holding the camera): show/hide the wrist display
    if (Side == EHandSide::Left && WristDisplay)
    {
        WristDisplay->ToggleShown();
        return;
    }
    Announce(Side == EHandSide::Left ? TEXT("Left Trigger") : TEXT("Right Trigger"), FColor::Yellow);
}

void AVRSwimPawn::HapticTick(EControllerHand Hand)
{
    if (APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        PC->SetHapticsByValue(1.f, 0.6f, Hand);   // frequency, amplitude

        FTimerHandle& Timer = (Hand == EControllerHand::Left) ? LeftHapticTimer : RightHapticTimer;
        GetWorldTimerManager().SetTimer(
            Timer, FTimerDelegate::CreateUObject(this, &AVRSwimPawn::StopHaptic, Hand), 0.05f, false);
    }
}

void AVRSwimPawn::StopHaptic(EControllerHand Hand)
{
    if (APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        PC->SetHapticsByValue(0.f, 0.f, Hand);
    }
}

// Called by the stroke detector every frame a hand is stroking.
// The movement component decides whether it counts (in water / floating) or is ignored.
void AVRSwimPawn::HandleStroke(EHandSide Hand, FVector Impulse)
{
    Swim->AddStrokeImpulse(Impulse);
}

// Console: DebugStroke. Fakes a forward stroke so you can test without a headset.
void AVRSwimPawn::DebugStroke()
{
    Swim->AddStrokeImpulse(GetActorForwardVector() * 100.f);
}

// Console: DebugDive. Fakes a strong downward stroke (should dive when floating at the surface).
void AVRSwimPawn::DebugDive()
{
    Swim->AddStrokeImpulse(FVector(0.f, 0.f, -100.f));
}

// One turn per flick: fire when the stick passes 0.7, re-arm when it falls back under 0.3
void AVRSwimPawn::OnSnapTurn(const FInputActionValue& Value)
{
    const float X = Value.Get<float>();
    if (FMath::Abs(X) < 0.3f)
    {
        bSnapLatched = false;
    }
    else if (FMath::Abs(X) > 0.7f && !bSnapLatched)
    {
        bSnapLatched = true;
        Comfort->SnapTurn(X);
    }
}

void AVRSwimPawn::OnSnapTurnReleased() { bSnapLatched = false; }

void AVRSwimPawn::OnMove(const FInputActionValue& Value)
{
    bDebugStick = false;
    MoveStick = Value.Get<FVector2D>();
}

void AVRSwimPawn::ApplyWalkInput()
{
    // The stick walks on land and wades through shallows; in deeper water you swim with your arms
    if (!Swim || !(Swim->IsWalking() || Swim->CanWade() || Swim->IsFloating()) || !Camera) return;

    FVector2D Stick = MoveStick;
    // Forward/back is read straight from the left stick's Y axis (the action only carries left/right)
    if (const APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        const float Fwd = PC->GetInputAnalogKeyState(EKeys::OculusTouch_Left_Thumbstick_Y);
        Stick.Y = FMath::Abs(Fwd) > FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY)) ? Fwd : PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
    }
    const float Mag = Stick.Size();
    if (Mag < MoveDeadZone) return;
    // Rescale so movement starts at zero just past the dead zone
    Stick = Stick / Mag * FMath::Clamp((Mag - MoveDeadZone) / (1.f - MoveDeadZone), 0.f, 1.f);

    // Forward = where the head faces (flattened)
    const FRotator Yaw(0.f, Camera->GetComponentRotation().Yaw, 0.f);
    const FVector Dir = Yaw.RotateVector(FVector(Stick.Y, Stick.X, 0.f));
    AddMovementInput(Dir, 1.f);
}

void AVRSwimPawn::ToggleVignette()
{
    Comfort->bVignetteEnabled = !Comfort->bVignetteEnabled;
    Announce(Comfort->bVignetteEnabled ? TEXT("Vignette ON") : TEXT("Vignette OFF"), FColor::White);
}

void AVRSwimPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    // ---- EX 10 debug: slide the origin to prove hand velocity ignores origin motion ----
    if (bDebugMoveOrigin)
    {
        AddActorWorldOffset(FVector(DebugOriginSpeed * DeltaSeconds, 0.f, 0.f));
    }

    // Chest strap follows the headset (the holstered camera rides along with it)
    UpdateCameraHolster();

    // Thumbstick walking on land (fed before the movement component ticks next frame)
    ApplyWalkInput();

    // ---- Debug drawing: everything below obeys the one master switch (console: Swim.Debug 0/1) ----
    if (!SwimDebug::IsEnabled()) return;

    UWorld* World = GetWorld();

    // Hand velocity arrows (EX 10)
    if (bDrawVelocityArrows)
    {
        auto DrawArrow = [this, World](const UMotionControllerComponent* Hand,
                                       const UHandMotionTracker* Tracker, const FColor& Color)
        {
            const FVector Vel = Tracker->GetWorldVelocity();
            if (Vel.Size() < 1.f) return;   // nothing to draw when still
            const FVector Start = Hand->GetComponentLocation();
            DrawDebugDirectionalArrow(World, Start, Start + Vel * VelocityArrowScale,
                                      10.f, Color, false, -1.f, 0, 1.5f);
        };
        DrawArrow(LeftController, LeftTracker, FColor::Cyan);
        DrawArrow(RightController, RightTracker, FColor::Yellow);
    }

    // Thrust arrow (EX 11): the push the strokes are producing right now
    const FVector Accel = StrokeDetector->GetThrustAcceleration();
    if (Accel.Size() > 1.f)
    {
        const FVector Start = Camera->GetComponentLocation() + Camera->GetForwardVector() * 50.f;
        DrawDebugDirectionalArrow(World, Start, Start + Accel * ThrustArrowScale,
                                  15.f, FColor::Green, false, -1.f, 0, 3.f);
    }

    // Water probe (EX 12): the body point used for water tests. Blue = in water, yellow = not.
    DrawDebugSphere(World, Swim->GetProbeLocation(), Swim->ProbeRadius, 12,
                    Swim->IsInWater() ? FColor::Blue : FColor::Yellow, false, -1.f, 0, 1.f);

    // Spheres glued to the controllers
    DrawDebugSphere(World, LeftController->GetComponentLocation(),  HandSphereRadius, 12, FColor::Cyan,   false, -1.f, 0, 1.f);
    DrawDebugSphere(World, RightController->GetComponentLocation(), HandSphereRadius, 12, FColor::Yellow, false, -1.f, 0, 1.f);

    // Photo camera grab range: green when a hand could grab it now (hidden while it's held)
    if (PhotoCamera && PhotoCamera->GetState() != EPhotoCameraState::Held)
    {
        const bool bReachable = PhotoCamera->CanBeGrabbedBy(LeftController) || PhotoCamera->CanBeGrabbedBy(RightController);
        DrawDebugSphere(World, PhotoCamera->GetActorLocation(), PhotoCamera->GrabRadius, 12,
                        bReachable ? FColor::Green : FColor(120, 120, 120), false, -1.f, 0, 0.5f);
    }

    // Axes at the origin: should NOT move when you physically walk
    DrawDebugCoordinateSystem(World, VROrigin->GetComponentLocation(), VROrigin->GetComponentRotation(),
                              30.f, false, -1.f, 0, 2.f);
}

void AVRSwimPawn::ToggleMenu()
{
    if (ADiveMenu* Open = ActiveMenu.Get())
    {
        Open->Close();
        ActiveMenu = nullptr;
        return;
    }
    if (!MenuClass || !Camera) return;

    // In front of the eyes, level (only the head's turn left/right), turned to face you
    const FRotator Yaw(0.f, Camera->GetComponentRotation().Yaw, 0.f);
    const FVector Location = Camera->GetComponentLocation() + Yaw.RotateVector(MenuOffset);
    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ADiveMenu* Menu = GetWorld()->SpawnActor<ADiveMenu>(MenuClass, Location, Yaw + FRotator(0.f, 180.f, 0.f), Params);
    if (Menu)
    {
        // Swims along with you
        Menu->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
        ActiveMenu = Menu;
    }
    Announce(Menu ? TEXT("Menu open") : TEXT("Menu failed to open"), FColor::White);
}

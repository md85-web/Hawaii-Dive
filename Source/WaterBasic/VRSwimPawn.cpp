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
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"
#include "SwimDebug.h"
#include "SwimSettings.h"
#include "VRComfortComponent.h"
#include "WaterSoundscape.h"
#include "PhotoCamera.h"
#include "PhotoCameraComponent.h"
#include "DiveWatch.h"
#include "ExhaleBubbles.h"
#include "HandTouchPad.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "DiveMenu.h"
#include "DiveGear.h"
#include "ProgressionSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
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

    // Gloved hands (made by hands_import.py): open and gripped, one pair per side. Falls back to the sphere if missing.
    static ConstructorHelpers::FObjectFinder<UStaticMesh> OpenL(TEXT("/Game/Hands/SM_Hand_Open_L/StaticMeshes/SM_Hand_Open_L.SM_Hand_Open_L"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> OpenR(TEXT("/Game/Hands/SM_Hand_Open_R/StaticMeshes/SM_Hand_Open_R.SM_Hand_Open_R"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> GripL(TEXT("/Game/Hands/SM_Hand_Grip_L/StaticMeshes/SM_Hand_Grip_L.SM_Hand_Grip_L"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> GripR(TEXT("/Game/Hands/SM_Hand_Grip_R/StaticMeshes/SM_Hand_Grip_R.SM_Hand_Grip_R"));
    if (OpenL.Succeeded() && OpenR.Succeeded() && GripL.Succeeded() && GripR.Succeeded())
    {
        HandOpen[0] = OpenL.Object; HandOpen[1] = OpenR.Object;
        HandGrip[0] = GripL.Object; HandGrip[1] = GripR.Object;
        LeftHandMesh->SetStaticMesh(HandOpen[0]);
        RightHandMesh->SetStaticMesh(HandOpen[1]);
        LeftHandMesh->SetWorldScale3D(FVector(1.f));
        RightHandMesh->SetWorldScale3D(FVector(1.f));
        SeatHand(EHandSide::Left);
        SeatHand(EHandSide::Right);
    }

    // EX 10 + EX 11 components (not attached to anything; they just tick)
    LeftTracker = CreateDefaultSubobject<UHandMotionTracker>(TEXT("LeftTracker"));
    RightTracker = CreateDefaultSubobject<UHandMotionTracker>(TEXT("RightTracker"));
    StrokeDetector = CreateDefaultSubobject<UStrokeDetector>(TEXT("StrokeDetector"));

    // EX 12: the real swim movement (replaces the temporary drag movement)
    Swim = CreateDefaultSubobject<USwimMovementComponent>(TEXT("Swim"));
    Swim->bSurfaceUsesWaterDrag = true;   // surface paddling shouldn't coast like it's in the air
    Swim->GlideDragScale = 0.6f;          // glide on after a stroke
    static ConstructorHelpers::FObjectFinder<UInputAction> TiltAsset(TEXT("/Game/Game/InputActions/IA_SwimTilt.IA_SwimTilt"));
    if (TiltAsset.Succeeded()) SwimTiltAction = TiltAsset.Object;
    static ConstructorHelpers::FObjectFinder<UInputAction> ForwardAsset(TEXT("/Game/Game/InputActions/IA_WalkForward.IA_WalkForward"));
    if (ForwardAsset.Succeeded()) WalkForwardAction = ForwardAsset.Object;
    static ConstructorHelpers::FObjectFinder<UInputAction> SprintAsset(TEXT("/Game/Game/InputActions/IA_Sprint.IA_Sprint"));
    if (SprintAsset.Succeeded()) SprintAction = SprintAsset.Object;
    
    // EX 13: comfort (vignette + snap turn)
    Comfort = CreateDefaultSubobject<UVRComfortComponent>(TEXT("Comfort"));
    Soundscape = CreateDefaultSubobject<UWaterSoundscape>(TEXT("Soundscape"));
    Gear = CreateDefaultSubobject<UDiveGearComponent>(TEXT("Gear"));

    // Photo hunt: chest strap. Attached to the tracking origin and moved under the headset every
    // frame (UpdateCameraHolster). The camera itself is a separate actor spawned in BeginPlay.
    CameraHolster = CreateDefaultSubobject<USceneComponent>(TEXT("CameraHolster"));
    CameraHolster->SetupAttachment(VROrigin);

    PhotoCameraClass = APhotoCamera::StaticClass();

    // Dive watch: on the back of the left wrist, face toward the eyes when you raise it.
    // Hand space: X toward the fingers, Z out of the back of the hand, thumb at +Y on the left hand. The dial's up
    // is the pinky side and its 3 o'clock points at the fingers, like a real watch on the left wrist.
    Watch = CreateDefaultSubobject<UDiveWatch>(TEXT("Watch"));
    Watch->SetupAttachment(LeftHandMesh);
    // Measured on SM_Hand_Open_L: the cuff is an oval tube (6.8 cm wide, top surface at Z 2.3) from X -5.6 to 0, so the strap
    // plate (1.5 cm below the dial origin) rests on it at Z 3.8
    Watch->SetRelativeLocation(FVector(-2.8f, 0.f, 3.8f));
    Watch->SetRelativeRotation(FRotationMatrix::MakeFromXZ(FVector::ZAxisVector, -FVector::YAxisVector).Rotator());

    ExhaleBubbles = CreateDefaultSubobject<UExhaleBubbles>(TEXT("ExhaleBubbles"));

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

    Gear->Setup(CameraHolster);
    if (HandOpen[0])   // the gloves, not the sphere fallback
    {
        SeatHand(EHandSide::Left);
        SeatHand(EHandSide::Right);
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

void AVRSwimPawn::UpdateHolsterScale(float DeltaSeconds)
{
    if (!Camera) return;
    // Head height above the floor (the stage origin is the floor). Ignore it until tracking has reported.
    const float HeadZ = Camera->GetRelativeLocation().Z;
    if (HeadZ < 1.f) return;

    // Running max: a crouch or a look down is a dip, so keep the highest recent height for ~2 s, then let it fall
    if (HeadZ >= RecentHeadMax)
    {
        RecentHeadMax = HeadZ;
        RecentHeadHold = 2.f;
    }
    else if (RecentHeadHold > 0.f)
    {
        RecentHeadHold -= DeltaSeconds;
    }
    else
    {
        RecentHeadMax = FMath::FInterpTo(RecentHeadMax, HeadZ, DeltaSeconds, 1.f);
    }

    const float Target = FMath::Clamp(RecentHeadMax / FMath::Max(ReferenceEyeHeightCm, 1.f), MinHolsterScale, 1.f);
    if (!bHolsterScaleReady)
    {
        // Snap on the first reading, so the holsters don't slide down from full size when the game starts
        HolsterScale = Target;
        bHolsterScaleReady = true;
    }
    else
    {
        HolsterScale = FMath::FInterpTo(HolsterScale, Target, DeltaSeconds, 2.f);
    }
}

void AVRSwimPawn::UpdateWatchTouch()
{
    if (!Watch || !RightHandMesh) return;
    UMotionControllerComponent* Hand = GetHand(EHandSide::Right);
    // A hand that holds the camera or a tool never presses the watch
    const bool bFree = Hand && !(Gear && Gear->IsHolding(Hand)) && !(PhotoCamera && PhotoCamera->IsHeldBy(Hand));

    // Index fingertip: the far end of the glove mesh along the fingers (X), mid-way across it
    FVector Tip = RightHandMesh->GetComponentLocation();
    if (const UStaticMesh* Mesh = RightHandMesh->GetStaticMesh())
    {
        const FBox B = Mesh->GetBoundingBox();
        Tip = RightHandMesh->GetComponentTransform().TransformPosition(FVector(B.Max.X * 0.95f, (B.Min.Y + B.Max.Y) * 0.5f, (B.Min.Z + B.Max.Z) * 0.5f));
    }
    Watch->FeedFinger(Tip, bFree);
}

void AVRSwimPawn::UpdateCameraHolster()
{
    if (!CameraHolster || !Camera) return;

    // Only the head's yaw: looking down at the camera must not swing the strap away from your hand
    const FQuat Chest = VROrigin->GetComponentQuat() * FRotator(0.f, Camera->GetRelativeRotation().Yaw, 0.f).Quaternion();

    // The whole offset scales around the eyes, so a short player's strap and gear come down with them
    FVector Offset = HolsterChestOffset * HolsterScale;

    // Keep the lowest reach point (scooter clip) at least 25 cm above the floor, even when lying down.
    // Camera Z is in stage space, where 0 is the floor. Yaw only, so Z is unchanged by Chest.
    constexpr float MinReachHeightCm = 25.f;
    const float ChestZ = Camera->GetRelativeLocation().Z + Offset.Z;
    const float MinChestZ = MinReachHeightCm - UDiveGearComponent::LowestClipOffsetZ * HolsterScale;
    if (ChestZ < MinChestZ) Offset.Z += MinChestZ - ChestZ;

    CameraHolster->SetWorldLocationAndRotation(
        Camera->GetComponentLocation() + Chest.RotateVector(Offset), Chest);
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
                Input->BindAction(Trigger, ETriggerEvent::Completed, this, &AVRSwimPawn::OnTriggerReleased, Side);
            }
        };
        BindHand(LeftGripAction,  LeftTriggerAction,  EHandSide::Left);
        BindHand(RightGripAction, RightTriggerAction, EHandSide::Right);

        if (SnapTurnAction)
        {
            Input->BindAction(SnapTurnAction, ETriggerEvent::Triggered, this, &AVRSwimPawn::OnSnapTurn);
            Input->BindAction(SnapTurnAction, ETriggerEvent::Completed, this, &AVRSwimPawn::OnSnapTurnReleased);
        }

        if (WalkForwardAction)
        {
            Input->BindAction(WalkForwardAction, ETriggerEvent::Triggered, this, &AVRSwimPawn::OnWalkForward);
            Input->BindAction(WalkForwardAction, ETriggerEvent::Completed, this, &AVRSwimPawn::OnWalkForwardReleased);
        }
        if (SprintAction)
        {
            Input->BindAction(SprintAction, ETriggerEvent::Started, this, &AVRSwimPawn::OnSprint);
        }
        if (SwimTiltAction)
        {
            Input->BindAction(SwimTiltAction, ETriggerEvent::Triggered, this, &AVRSwimPawn::OnSwimTilt);
            Input->BindAction(SwimTiltAction, ETriggerEvent::Completed, this, &AVRSwimPawn::OnSwimTiltReleased);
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

FTransform AVRSwimPawn::HandGripPose(const FVector& Forward, const FVector& Back, const FVector& Fist)
{
    // The middle of the closed fist in the hand meshes' own space (gen_hands.py)
    static const FVector MeshFist(5.5f, 0.f, -2.3f);
    const FQuat Rotation = FRotationMatrix::MakeFromXZ(Forward, Back).ToQuat();
    return FTransform(Rotation, Fist - Rotation.RotateVector(MeshFist));
}

void AVRSwimPawn::SeatHand(EHandSide Side)
{
    UStaticMeshComponent* Mesh = Side == EHandSide::Left ? LeftHandMesh.Get() : RightHandMesh.Get();
    UMotionControllerComponent* Hand = GetHand(Side);
    if (!Mesh || !Hand) return;

    // OpenXR grip pose: origin in the palm where the handle sits, +X up the handle toward the thumb,
    // +Y to the right for both hands. So the palms face each other, the back of the hand faces out,
    // and the fingers run across the handle, tipped a little toward the thumb as a relaxed wrist is.
    const float Tilt = FMath::DegreesToRadians(30.f);
    const float Outward = Side == EHandSide::Left ? -1.f : 1.f;
    if (Mesh->GetAttachParent() != Hand)
    {
        Mesh->AttachToComponent(Hand, FAttachmentTransformRules::KeepRelativeTransform);
    }
    Mesh->SetRelativeTransform(HandGripPose(FVector(FMath::Sin(Tilt), 0.f, -FMath::Cos(Tilt)),
                                            FVector(0.f, Outward, 0.f), FVector::ZeroVector));
}

void AVRSwimPawn::SetHandPose(EHandSide Side, bool bGrip)
{
    const int32 i = Side == EHandSide::Left ? 0 : 1;
    UStaticMeshComponent* Mesh = i == 0 ? LeftHandMesh.Get() : RightHandMesh.Get();
    UStaticMesh* Want = bGrip ? HandGrip[i].Get() : HandOpen[i].Get();
    if (Mesh && Want && Mesh->GetStaticMesh() != Want) Mesh->SetStaticMesh(Want);
}

void AVRSwimPawn::OnGrip(EHandSide Side)
{
    SetHandPose(Side, true);
    const bool bLeft = (Side == EHandSide::Left);
    HapticTick(ToControllerHand(Side));

    // Grip near the camera grabs it. That hand then holds the camera instead of swimming.
    UMotionControllerComponent* Hand = GetHand(Side);
    if (PhotoCamera && PhotoCamera->CanBeGrabbedBy(Hand))
    {
        PhotoCamera->Grab(Hand, ToControllerHand(Side), GetAim(Side));
        // While it's held the glove wraps the camera's side grip, like a real one
        UStaticMeshComponent* Mesh = bLeft ? LeftHandMesh.Get() : RightHandMesh.Get();
        const float Outward = bLeft ? -1.f : 1.f;
        Mesh->AttachToComponent(PhotoCamera->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
        Mesh->SetRelativeTransform(HandGripPose(FVector::XAxisVector, FVector(0.f, Outward, 0.f),
                                                APhotoCamera::GripPoint(ToControllerHand(Side))));
        StrokeDetector->SetHandBusy(Side, true);
        Announce(bLeft ? TEXT("Left hand: camera") : TEXT("Right hand: camera"), FColor::Green);
        return;
    }

    // Grip near a piece of gear or a supply takes it in that hand
    if (Gear->TryGrab(Hand, GetAim(Side)))
    {
        StrokeDetector->SetHandBusy(Side, true);
        return;
    }

    Announce(bLeft ? TEXT("Left Grip") : TEXT("Right Grip"), FColor::Cyan);
    StrokeDetector->SetHandGripped(Side, true);
}

void AVRSwimPawn::OnGripReleased(EHandSide Side)
{
    SetHandPose(Side, false);
    // Letting go of the camera: it clips back onto the strap if it's near it, otherwise floats
    if (PhotoCamera && PhotoCamera->IsHeldBy(GetHand(Side)))
    {
        PhotoCamera->Release();
        SeatHand(Side);
        StrokeDetector->SetHandBusy(Side, false);
        return;
    }
    if (Gear->TryRelease(GetHand(Side)))
    {
        StrokeDetector->SetHandBusy(Side, false);
        return;
    }
    StrokeDetector->SetHandGripped(Side, false);
}

void AVRSwimPawn::UpdateMenuPointers()
{
    UWorld* World = GetWorld();
    if (!World) return;

    // Lazily build the beams (thin cubes)
    if (!Beam[0])
    {
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        for (int32 i = 0; i < 2; ++i)
        {
            for (int32 k = 0; k < 2; ++k)
            {
                UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
                M->SetupAttachment(GetRootComponent());
                M->SetStaticMesh(Cube);
                M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                M->SetCollisionProfileName(TEXT("NoCollision"));
                M->SetCastShadow(false);
                M->SetGenerateOverlapEvents(false);
                if (Mat)
                {
                    UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Mat, M);
                    MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.3f, 0.9f, 1.f));
                    M->SetMaterial(0, MID);
                }
                M->RegisterComponent();
                M->SetVisibility(false);
                if (k == 0) Beam[i] = M; else BeamDot[i] = M;
            }
        }
    }

    // A menu is "open" while any of its pads exists
    bool bMenuOpen = false;
    const TArray<TWeakObjectPtr<UHandTouchPad>>& Pads = UHandTouchPad::GetAll();
    for (const TWeakObjectPtr<UHandTouchPad>& P : Pads)
    {
        if (P.IsValid() && Cast<ADiveMenu>(P->GetOwner())) { bMenuOpen = true; break; }
    }

    TSet<UHandTouchPad*> HoveredNow;
    for (int32 i = 0; i < 2; ++i)
    {
        const EHandSide Side = i == 0 ? EHandSide::Left : EHandSide::Right;
        UMotionControllerComponent* Aim = GetAim(Side);
        if (!Aim || !Aim->IsTracked()) Aim = GetHand(Side);
        const bool bHoldingCamera = PhotoCamera && PhotoCamera->IsHeldBy(GetHand(Side));
        Hovered[i].Reset();

        float BestT = 400.f;
        UHandTouchPad* Best = nullptr;
        if (Aim && !bHoldingCamera)
        {
            const FVector O = Aim->GetComponentLocation();
            const FVector D = Aim->GetForwardVector();
            for (const TWeakObjectPtr<UHandTouchPad>& P : Pads)
            {
                float T;
                if (P.IsValid() && !P->bTouchToPress && P->RayHit(O, D, BestT, T) && T < BestT) { BestT = T; Best = P.Get(); }
            }
        }
        const bool bShow = Aim && !bHoldingCamera && (Best || bMenuOpen);
        if (Beam[i]) Beam[i]->SetVisibility(bShow);
        if (BeamDot[i]) BeamDot[i]->SetVisibility(bShow && Best);
        if (!bShow || !Aim) continue;

        if (Best) { Hovered[i] = Best; HoveredNow.Add(Best); }
        const float Len = Best ? BestT : 150.f;
        const FVector O = Aim->GetComponentLocation();
        const FVector D = Aim->GetForwardVector();
        const FRotator Rot = D.Rotation();
        Beam[i]->SetWorldLocationAndRotation(O + D * Len * 0.5f, Rot);
        Beam[i]->SetWorldScale3D(FVector(Len / 100.f, 0.004f, 0.004f));
        if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Beam[i]->GetMaterial(0)))
            MID->SetVectorParameterValue(TEXT("Color"), Best ? FLinearColor(0.4f, 1.f, 0.55f) : FLinearColor(0.3f, 0.9f, 1.f));
        if (Best)
        {
            BeamDot[i]->SetWorldLocationAndRotation(O + D * Len, Rot);
            BeamDot[i]->SetWorldScale3D(FVector(0.012f, 0.012f, 0.012f));
        }
    }
    for (const TWeakObjectPtr<UHandTouchPad>& P : Pads)
    {
        if (UHandTouchPad* Pad = P.Get()) Pad->SetHovered(HoveredNow.Contains(Pad));
    }
}

bool AVRSwimPawn::TryPointerSelect(EHandSide Side)
{
    UHandTouchPad* Pad = Hovered[Side == EHandSide::Left ? 0 : 1].Get();
    if (!Pad) return false;
    Pad->PressFromPointer(ToControllerHand(Side));
    return true;
}

void AVRSwimPawn::OnTrigger(EHandSide Side)
{
    // A button under the laser: the trigger presses it
    if (TryPointerSelect(Side)) return;

    // The trigger of the hand holding the camera is the shutter. The camera does its own text and haptics.
    if (PhotoCamera && PhotoCamera->IsHeldBy(GetHand(Side)))
    {
        PhotoCamera->TakePhoto();
        return;
    }
    // Holding gear: the trigger works it (flashlight on/off, scooter, flare gun)
    if (Gear->TryUse(GetHand(Side), ToControllerHand(Side))) return;
    // Left trigger (empty hand): the watch changes mode. Right trigger (empty hand): in fish finder mode, the next fish.
    if (Watch)
    {
        if (Side == EHandSide::Left) { Watch->NextMode(); return; }
        if (Watch->GetMode() == EWatchMode::FishFinder) { Watch->NextFish(); return; }
    }
    Announce(Side == EHandSide::Left ? TEXT("Left Trigger") : TEXT("Right Trigger"), FColor::Yellow);
}

void AVRSwimPawn::OnTriggerReleased(EHandSide Side)
{
    Gear->StopUse(GetHand(Side));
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
    // An off-centre stroke also twists you
    const UMotionControllerComponent* Controller = GetHand(Hand);
    if (Controller) Swim->AddTwistImpulse(Controller->GetComponentLocation() - Swim->GetProbeLocation(), Impulse);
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
    // In the water the stick turns you smoothly (with a little carry-on); on land it stays a comfort snap turn
    if (USwimSettings::Get()->UseStickYaw() && (Swim->IsInWater() || (Swim->IsFloating() && !Swim->IsWalking())))
    {
        TurnStick = FMath::Abs(X) < 0.25f ? 0.f : FMath::Sign(X) * (FMath::Abs(X) - 0.25f) / 0.75f;
        return;
    }
    TurnStick = 0.f;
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

void AVRSwimPawn::OnSnapTurnReleased() { bSnapLatched = false; TurnStick = 0.f; }

void AVRSwimPawn::OnWalkForward(const FInputActionValue& Value) { ForwardStick = Value.Get<float>(); }
void AVRSwimPawn::OnSprint() { Swim->bSprinting = true; }

// Stick pushed forward = head down, pulled back = head up
void AVRSwimPawn::OnSwimTilt(const FInputActionValue& Value)
{
    const float Y = Value.Get<float>();
    if (!USwimSettings::Get()->UseStickPitch()) { TiltStick = 0.f; return; }
    TiltStick = FMath::Abs(Y) < 0.35f ? 0.f : FMath::Sign(Y) * (FMath::Abs(Y) - 0.35f) / 0.65f;
}

static FAutoConsoleCommandWithWorldAndArgs GSwimStick(TEXT("Swim.Stick"), TEXT("Swim.Stick <turn -1..1> <tilt -1..1>: hold the right stick (testing)"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
    {
        APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
        if (AVRSwimPawn* P = PC ? Cast<AVRSwimPawn>(PC->GetPawn()) : nullptr)
        {
            P->SetTestStick(Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.f, Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f);
        }
    }));

void AVRSwimPawn::OnMove(const FInputActionValue& Value)
{
    bDebugStick = false;
    MoveStick = Value.Get<FVector2D>();
}

void AVRSwimPawn::ApplyWalkInput()
{
    // The stick walks on land and wades through shallows; in deeper water you swim with your arms
#if !UE_BUILD_SHIPPING
    const bool bDevFly = Swim && Swim->IsDevFly();
#else
    const bool bDevFly = false;
#endif
    if (!Swim || !Camera || (!bDevFly && !(Swim->IsWalking() || Swim->CanWade() || Swim->IsFloating()))) return;

    FVector2D Stick = MoveStick;
    // Forward/back is read straight from the left stick's Y axis (the action only carries left/right)
    if (const APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        const float Fwd = PC->GetInputAnalogKeyState(EKeys::OculusTouch_Left_Thumbstick_Y);
        Stick.Y = FMath::Abs(Fwd) > FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY)) ? Fwd : PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY);
    }
    if (FMath::Abs(ForwardStick) > FMath::Abs(Stick.Y)) Stick.Y = ForwardStick;
    const float Mag = Stick.Size();
    if (Mag < MoveDeadZone)
    {
        Swim->bSprinting = false;
        return;
    }
    // Rescale so movement starts at zero just past the dead zone
    Stick = Stick / Mag * FMath::Clamp((Mag - MoveDeadZone) / (1.f - MoveDeadZone), 0.f, 1.f);

    // Forward = where the head faces (flattened)
    const FRotator Yaw(0.f, Camera->GetComponentRotation().Yaw, 0.f);
    FVector Dir = Yaw.RotateVector(FVector(Stick.Y, Stick.X, 0.f));
    // Dev fly: the stick flies where the head looks (up and down too)
    if (bDevFly) Dir = Camera->GetForwardVector() * Stick.Y + Camera->GetRightVector() * Stick.X;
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
    UpdateMenuPointers();

    // ---- EX 10 debug: slide the origin to prove hand velocity ignores origin motion ----
    if (bDebugMoveOrigin)
    {
        AddActorWorldOffset(FVector(DebugOriginSpeed * DeltaSeconds, 0.f, 0.f));
    }

    // Chest strap follows the headset (the holstered camera rides along with it); gear slots follow the strap
    UpdateHolsterScale(DeltaSeconds);
    UpdateCameraHolster();
    if (Gear) Gear->SetHolsterScale(HolsterScale);
    UpdateWatchTouch();

    // Thumbstick walking on land (fed before the movement component ticks next frame)
    ApplyWalkInput();
    // Right stick read straight from the hardware as well (the input actions only carry one axis reliably):
    // left/right turns you, up/down tips you, while swimming. The larger of the two sources wins.
    float TurnIn = TurnStick, TiltIn = TiltStick;
    if (const APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        const USwimSettings* SS = USwimSettings::Get();
        const bool bSwimming = Swim->IsInWater() || (Swim->IsFloating() && !Swim->IsWalking());
        if (bSwimming)
        {
            auto Pick = [&](const FKey& A, const FKey& B) { const float x = PC->GetInputAnalogKeyState(A), y = PC->GetInputAnalogKeyState(B); return FMath::Abs(x) > FMath::Abs(y) ? x : y; };
            auto Dead = [](float s, float d) { return FMath::Abs(s) < d ? 0.f : FMath::Sign(s) * (FMath::Abs(s) - d) / (1.f - d); };
            const float RX = Dead(Pick(EKeys::OculusTouch_Right_Thumbstick_X, EKeys::Gamepad_RightX), 0.2f);
            const float RY = Dead(Pick(EKeys::OculusTouch_Right_Thumbstick_Y, EKeys::Gamepad_RightY), 0.2f);
            if (FMath::Abs(RX) > FMath::Abs(TurnIn)) TurnIn = RX;
            if (FMath::Abs(RY) > FMath::Abs(TiltIn)) TiltIn = RY;
            if (!SS->UseStickYaw()) TurnIn = 0.f;
            if (!SS->UseStickPitch()) TiltIn = 0.f;
        }
    }
    Swim->SetTurnInput(TurnIn, -TiltIn);   // stick forward = head up, back = head down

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
    // never closer than 80 cm, whatever an old Blueprint default says
    FVector Offset = MenuOffset; Offset.X = FMath::Max(Offset.X, 80.f);
    const FVector Location = Camera->GetComponentLocation() + Yaw.RotateVector(Offset);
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

#include "PhotoCamera.h"
#include "PhotoCameraComponent.h"
#include "PhotoCameraSettings.h"
#include "PhotoJournalSubsystem.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPhotoCameraActor, Log, All);

APhotoCamera::APhotoCamera()
{
    // Only the lanyard check needs a tick, and only while floating (SetState turns it on and off)
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickInterval = 0.25f;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    // Unscaled root, scaled box under it, so the lens and its text aren't squashed by the box's scale
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneAsset(TEXT("/Engine/BasicShapes/Plane.Plane"));

    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    Body->SetupAttachment(Root);
    Body->SetRelativeScale3D(FVector(0.05f, 0.1f, 0.07f));   // 5 x 10 x 7 cm
    Body->SetRelativeLocation(FVector(-2.5f, 0.f, 0.f));     // front face at the lens
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // never pushes the swimmer or blocks photos
    Body->SetGenerateOverlapEvents(false);
    if (CubeAsset.Succeeded()) Body->SetStaticMesh(CubeAsset.Object);
    // Detailed camera model (made by hands_import.py), authored with its front face at the lens (X = 0)
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CameraModel(TEXT("/Game/Camera/SM_PhotoCamera/StaticMeshes/SM_PhotoCamera.SM_PhotoCamera"));
    if (CameraModel.Succeeded())
    {
        Body->SetStaticMesh(CameraModel.Object);
        Body->SetRelativeScale3D(FVector(1.f));
        Body->SetRelativeLocation(FVector::ZeroVector);
    }

    Lens = CreateDefaultSubobject<UPhotoCameraComponent>(TEXT("Lens"));
    Lens->SetupAttachment(Root);

    // Looks exactly where the lens looks. Only renders when we ask (CaptureScene), never on its own.
    Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Capture"));
    Capture->SetupAttachment(Lens);
    Capture->bCaptureEveryFrame = false;
    Capture->bCaptureOnMovement = false;
    Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;   // tonemapped, like the eye sees it

    // Screen on the back face. The engine plane faces +Z; pitching it 90 degrees turns that to -X,
    // toward the diver holding the camera. Scale X = height (5 cm), Y = width (8.8 cm): 16:9.
    Screen = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Screen"));
    Screen->SetupAttachment(Root);
    Screen->SetRelativeLocation(FVector(-5.1f, 0.f, 0.f));
    Screen->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
    Screen->SetRelativeScale3D(FVector(0.05f, 0.088f, 1.f));
    Screen->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Screen->SetGenerateOverlapEvents(false);
    Screen->SetCastShadow(false);
    if (PlaneAsset.Succeeded()) Screen->SetStaticMesh(PlaneAsset.Object);

    // Default screen material (made by the editor script setup_camera_screen.py). The settings asset can override.
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ScreenMat(TEXT("/Game/UI/Camera/M_CameraScreen.M_CameraScreen"));
    if (ScreenMat.Succeeded()) DefaultScreenMaterial = ScreenMat.Object;

    // Frame finder: four thin bars and a post, all just visuals (no collision, no shadow)
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    FrameFinder = CreateDefaultSubobject<USceneComponent>(TEXT("FrameFinder"));
    FrameFinder->SetupAttachment(Root);
    const auto MakeBar = [&](const TCHAR* Name) -> UStaticMeshComponent*
    {
        UStaticMeshComponent* Bar = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Bar->SetupAttachment(FrameFinder);
        Bar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Bar->SetGenerateOverlapEvents(false);
        Bar->SetCastShadow(false);
        if (CubeAsset.Succeeded()) Bar->SetStaticMesh(CubeAsset.Object);
        if (ShapeMat.Succeeded()) Bar->SetMaterial(0, ShapeMat.Object);
        return Bar;
    };
    FrameTop = MakeBar(TEXT("FrameTop"));
    FrameBottom = MakeBar(TEXT("FrameBottom"));
    FrameLeft = MakeBar(TEXT("FrameLeft"));
    FrameRight = MakeBar(TEXT("FrameRight"));
    FramePost = MakeBar(TEXT("FramePost"));

    // Dark backing plate for the film count on the rear face (the digits themselves are made in BeginPlay)
    FilmPlate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FilmPlate"));
    FilmPlate->SetupAttachment(Root);
    FilmPlate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FilmPlate->SetGenerateOverlapEvents(false);
    FilmPlate->SetCastShadow(false);
    if (CubeAsset.Succeeded()) FilmPlate->SetStaticMesh(CubeAsset.Object);
    if (ShapeMat.Succeeded()) FilmPlate->SetMaterial(0, ShapeMat.Object);

    LayoutFrameFinder();
    LayoutFilmCounter();
}

void APhotoCamera::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    LayoutFrameFinder();
    LayoutFilmCounter();
}

void APhotoCamera::LayoutFrameFinder()
{
    if (!FrameFinder) return;
    // Cube is 100 cm, so scale = cm / 100. The frame lies in the YZ plane (facing +X like the lens).
    const float W = FrameSize.X, H = FrameSize.Y, T = FrameBarThickness;
    FrameFinder->SetRelativeLocation(FVector(0.f, 0.f, FrameHeight));
    FrameTop->SetRelativeLocation(FVector(0.f, 0.f, (H + T) * 0.5f));
    FrameTop->SetRelativeScale3D(FVector(T, W + 2.f * T, T) / 100.f);
    FrameBottom->SetRelativeLocation(FVector(0.f, 0.f, -(H + T) * 0.5f));
    FrameBottom->SetRelativeScale3D(FVector(T, W + 2.f * T, T) / 100.f);
    FrameLeft->SetRelativeLocation(FVector(0.f, -(W + T) * 0.5f, 0.f));
    FrameLeft->SetRelativeScale3D(FVector(T, T, H) / 100.f);
    FrameRight->SetRelativeLocation(FVector(0.f, (W + T) * 0.5f, 0.f));
    FrameRight->SetRelativeScale3D(FVector(T, T, H) / 100.f);

    // Post from the top of the body (3.5 cm above the lens axis) up to the bottom bar
    const float BodyTop = 3.5f;
    const float FrameBottomZ = FrameHeight - H * 0.5f - T;
    const float PostLen = FMath::Max(0.1f, FrameBottomZ - BodyTop);
    FramePost->SetRelativeLocation(FVector(-1.5f, 0.f, BodyTop + PostLen * 0.5f - FrameHeight));
    FramePost->SetRelativeScale3D(FVector(1.f, 1.f, PostLen) / 100.f);
}

void APhotoCamera::LayoutFilmCounter()
{
    if (FilmPlate)
    {
        // Cube is 100 cm, so scale = cm / 100. Thin slab just behind the digits, lying on the rear face (plane of YZ).
        const float Thickness = 0.1f;
        FilmPlate->SetRelativeLocation(FilmCounterOffset + FVector(Thickness, 0.f, 0.f));
        FilmPlate->SetRelativeScale3D(FVector(Thickness, FilmPlateSize.X, FilmPlateSize.Y) / 100.f);
    }
    if (FilmText)
    {
        FilmText->SetRelativeLocation(FilmCounterOffset);
        FilmText->SetWorldSize(FilmDigitSize);
    }
}

void APhotoCamera::RefreshFilmCounter()
{
    if (!FilmText || !Lens) return;

    // Only touch the text when the number changes (shot, hold, release, reload)
    const int32 Film = Lens->GetFilmRemaining();     // -1 = unlimited
    if (Film == ShownFilm) return;
    ShownFilm = Film;

    FColor Color(140, 230, 255);                     // soft cyan
    if (Film == 0) Color = FColor(255, 90, 70);      // red: empty
    else if (Film > 0 && Film <= 5) Color = FColor(255, 170, 90);   // amber: nearly out

    FilmText->SetText(FText::FromString(Film < 0 ? FString(TEXT("--")) : FString::FromInt(Film)));
    FilmText->SetTextRenderColor(Color);
}

void APhotoCamera::BeginPlay()
{
    Super::BeginPlay();
    LayoutFrameFinder();

    // The film count on the rear face (-X, the side the diver looks at). Made before SetupViewfinder so the
    // capture hides it too: the frame-finder shot is taken from behind the camera.
    if (!FilmText)
    {
        FilmText = NewObject<UTextRenderComponent>(this);
        FilmText->SetupAttachment(Root);
        FilmText->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));   // text reads from behind, facing -X
        FilmText->SetHorizontalAlignment(EHTA_Center);
        FilmText->SetVerticalAlignment(EVRTA_TextCenter);
        FilmText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        FilmText->SetGenerateOverlapEvents(false);
        FilmText->SetCastShadow(false);
        FilmText->RegisterComponent();
    }
    LayoutFilmCounter();
    if (FilmPlate)
    {
        if (UMaterialInstanceDynamic* MID = FilmPlate->CreateAndSetMaterialInstanceDynamic(0))
        {
            MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.02f, 0.03f, 0.04f));
        }
    }
    ShownFilm = -2;
    RefreshFilmCounter();
    for (UStaticMeshComponent* Bar : { FrameTop.Get(), FrameBottom.Get(), FrameLeft.Get(), FrameRight.Get(), FramePost.Get() })
    {
        if (!Bar) continue;
        if (UMaterialInstanceDynamic* MID = Bar->CreateAndSetMaterialInstanceDynamic(0))
        {
            MID->SetVectorParameterValue(TEXT("Color"), FrameColor);
        }
    }
    SetupViewfinder();
    // No viewfinder on the camera: the frame bars and the back screen are not drawn (the lens still captures the photo)
    if (FrameFinder) FrameFinder->SetVisibility(false, true);
    if (Screen) Screen->SetVisibility(false);
    if (Lens) Lens->OnShutter.AddDynamic(this, &APhotoCamera::HandleShutter);
}

void APhotoCamera::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopLiveViewfinder();
    if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ReviewTimer);
    Super::EndPlay(EndPlayReason);
}

// ------------------------------------------------------------------ Viewfinder

void APhotoCamera::SetupViewfinder()
{
    const UPhotoCameraSettings* S = Lens ? Lens->GetSettings() : GetDefault<UPhotoCameraSettings>();

    // Small render target, made at runtime so its size comes from the settings asset
    ViewfinderTarget = NewObject<UTextureRenderTarget2D>(this, TEXT("ViewfinderTarget"));
    ViewfinderTarget->RenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA8;
    ViewfinderTarget->ClearColor = FLinearColor::Black;
    ViewfinderTarget->InitAutoFormat(FMath::Max(16, S->ViewfinderResolution.X), FMath::Max(16, S->ViewfinderResolution.Y));
    ViewfinderTarget->UpdateResourceImmediate(true);

    Capture->TextureTarget = ViewfinderTarget;
    Capture->FOVAngle = S->FieldOfViewDeg;                     // horizontal FOV = the scoring cone's width
    Capture->MaxViewDistanceOverride = S->ViewfinderMaxDistance;   // don't draw what the murk hides anyway
    Capture->LODDistanceFactor = 2.f;                          // cheaper LODs: it's a tiny screen
    Capture->ShowFlags.SetMotionBlur(false);
    Capture->ShowFlags.SetPostProcessMaterial(false);
    RefreshCaptureHiding(nullptr);

    UMaterialInterface* ScreenBase = S->ViewfinderMaterial ? S->ViewfinderMaterial.Get() : DefaultScreenMaterial.Get();
    if (ScreenBase)
    {
        ViewfinderMaterial = UMaterialInstanceDynamic::Create(ScreenBase, this);
        ViewfinderMaterial->SetTextureParameterValue(S->ViewfinderTextureParameter, ViewfinderTarget);
        Screen->SetMaterial(0, ViewfinderMaterial);
    }
    else
    {
        UE_LOG(LogPhotoCameraActor, Warning,
               TEXT("%s: no Viewfinder Material in the camera settings, so the screen stays blank. ")
               TEXT("Make an unlit material with a Texture Sample Parameter 2D named '%s' into Emissive Color."),
               *GetName(), *S->ViewfinderTextureParameter.ToString());
    }

    // No capture here: the screen stays black until the first photo (or the live view, if enabled)
}

void APhotoCamera::RefreshCaptureHiding(AActor* Holder)
{
    Capture->ClearHiddenComponents();
    Capture->HideActorComponents(this);          // body, screen, result text
    if (Holder) Capture->HideActorComponents(Holder);   // the swimmer's hands and head gizmos
}

void APhotoCamera::CaptureViewfinder()
{
    if (Capture && ViewfinderTarget) Capture->CaptureScene();
}

void APhotoCamera::StartLiveViewfinder()
{
    UWorld* World = GetWorld();
    const UPhotoCameraSettings* S = Lens ? Lens->GetSettings() : GetDefault<UPhotoCameraSettings>();
    if (!World || S->ViewfinderRefreshHz <= 0.f) return;    // 0 Hz: screen only updates on the shutter

    World->GetTimerManager().SetTimer(LiveTimer, FTimerDelegate::CreateUObject(this, &APhotoCamera::CaptureViewfinder),
                                      1.f / S->ViewfinderRefreshHz, /*bLoop=*/true);
}

void APhotoCamera::StopLiveViewfinder()
{
    if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(LiveTimer);
}

void APhotoCamera::HandleShutter(const FPhotoResult& Result)
{
    RefreshFilmCounter();               // the shot used a frame (or the roll is empty now)
    if (Result.bOutOfFilm) return;      // nothing was taken: keep the live view

    // Freeze the screen on the photo, then go back to live if it's still in a hand.
    // The capture renders the exact view that was scored (eye through the frame, or the lens), once.
    StopLiveViewfinder();
    if (bHasPendingShot && Capture)
    {
        const float SavedFov = Capture->FOVAngle;
        Capture->SetUsingAbsoluteLocation(true);
        Capture->SetUsingAbsoluteRotation(true);
        Capture->SetWorldLocationAndRotation(PendingShotLocation, PendingShotDirection.Rotation());
        Capture->FOVAngle = PendingShotFov;
        CaptureViewfinder();
        Capture->FOVAngle = SavedFov;
        Capture->SetUsingAbsoluteLocation(false);
        Capture->SetUsingAbsoluteRotation(false);
        Capture->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
    }
    else
    {
        CaptureViewfinder();
    }

    // EX 17: a species' first photo, or a better one, goes into the journal as an image.
    // The capture above is what the lens saw at the shutter, so that's the photo.
    if (Result.bNewBest && Result.Species && ViewfinderTarget)
    {
        if (UPhotoJournalSubsystem* Journal = UPhotoJournalSubsystem::Get(this))
        {
            Journal->SaveBestPhoto(Result.Species, ViewfinderTarget);
        }
    }

    UWorld* World = GetWorld();
    const UPhotoCameraSettings* S = Lens ? Lens->GetSettings() : GetDefault<UPhotoCameraSettings>();
    if (World && S->ReviewSeconds > 0.f)
    {
        World->GetTimerManager().SetTimer(ReviewTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
        {
            if (State == EPhotoCameraState::Held) StartLiveViewfinder();
        }), S->ReviewSeconds, false);
    }
    else if (State == EPhotoCameraState::Held)
    {
        StartLiveViewfinder();
    }
}

// ------------------------------------------------------------------ Holding

void APhotoCamera::SetHolster(USceneComponent* InHolster)
{
    HolsterPoint = InHolster;
}

void APhotoCamera::SetState(EPhotoCameraState NewState)
{
    State = NewState;
    HeldBy = nullptr;
    RefreshFilmCounter();   // a dive may have reloaded the roll while it was clipped on

    // The aiming cone and the live viewfinder only mean something while you're holding it
    if (Lens) Lens->SetShowDebugCone(NewState == EPhotoCameraState::Held);
    if (NewState == EPhotoCameraState::Held)
    {
        StartLiveViewfinder();
    }
    else
    {
        StopLiveViewfinder();
        if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ReviewTimer);
    }

    // Only a floating camera needs to check the lanyard
    SetActorTickEnabled(NewState == EPhotoCameraState::Floating);
}

void APhotoCamera::Holster()
{
    USceneComponent* Strap = HolsterPoint.Get();
    if (!Strap)
    {
        UE_LOG(LogPhotoCameraActor, Warning, TEXT("%s: no holster set, staying where it is"), *GetName());
        return;
    }
    DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    AttachToComponent(Strap, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
    RefreshCaptureHiding(nullptr);
    SetState(EPhotoCameraState::Holstered);
}

bool APhotoCamera::CanBeGrabbedBy(const USceneComponent* Hand) const
{
    if (!Hand || State == EPhotoCameraState::Held) return false;

    // Clipped to this hand's own wrist: the other hand has to take it off
    if (State == EPhotoCameraState::Holstered && HolsterPoint.IsValid() && HolsterPoint->GetAttachParent() == Hand)
    {
        return false;
    }
    return FVector::DistSquared(Hand->GetComponentLocation(), GetActorLocation()) <= FMath::Square(GrabRadius);
}

void APhotoCamera::Grab(USceneComponent* Hand, EControllerHand HandId, USceneComponent* AimPose)
{
    if (!Hand) return;

    // The side grip sits in the fist (the grip pose) and the lens points along the controller ray (the aim pose),
    // which is where a held camera naturally points. The two poses are fixed to each other on the controller.
    DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    AttachToComponent(Hand, FAttachmentTransformRules::KeepWorldTransform);
    const FQuat Ray = AimPose ? Hand->GetComponentQuat().Inverse() * AimPose->GetComponentQuat() : FQuat::Identity;
    const FQuat Held = Ray * HeldRotation.Quaternion();
    SetActorRelativeLocation(-Held.RotateVector(GripPoint(HandId)));
    SetActorRelativeRotation(Held);

    RefreshCaptureHiding(Hand->GetOwner());
    SetState(EPhotoCameraState::Held);
    HeldBy = Hand;
    if (Lens) Lens->HapticHand = HandId;    // shutter buzz goes to the hand holding it
}

void APhotoCamera::Release()
{
    if (State != EPhotoCameraState::Held) return;

    DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    RefreshCaptureHiding(nullptr);

    const USceneComponent* Strap = HolsterPoint.Get();
    if (Strap && FVector::Dist(Strap->GetComponentLocation(), GetActorLocation()) <= ReholsterRadius)
    {
        Holster();
    }
    else
    {
        SetState(EPhotoCameraState::Floating);
    }
}

bool APhotoCamera::IsHeldBy(const USceneComponent* Hand) const
{
    return State == EPhotoCameraState::Held && Hand && HeldBy.Get() == Hand;
}

UTextureRenderTarget2D* APhotoCamera::GetViewfinderTexture() const
{
    return ViewfinderTarget;
}

bool APhotoCamera::GetShotView(FVector& OutLocation, FVector& OutDirection, float& OutFovDeg) const
{
    const UPhotoCameraSettings* S = Lens ? Lens->GetSettings() : GetDefault<UPhotoCameraSettings>();
    const FVector LensFwd = Lens ? Lens->GetForwardVector() : GetActorForwardVector();
    OutLocation = Lens ? Lens->GetComponentLocation() : GetActorLocation();
    OutDirection = LensFwd;
    OutFovDeg = S->FieldOfViewDeg;

    // The eye: the headset in VR, the viewport camera on desktop
    const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->PlayerCameraManager || !FrameFinder) return false;

    const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
    const FVector ToFrame = FrameFinder->GetComponentLocation() - Eye;
    const float Dist = ToFrame.Size();
    if (Dist < 5.f) return false;
    const FVector Dir = ToFrame / Dist;
    if (FVector::DotProduct(Dir, LensFwd) < FMath::Cos(FMath::DegreesToRadians(FrameMaxEyeAngle))) return false;

    // Looking through the frame: the photo is what the frame covers from the eye
    OutLocation = Eye;
    OutDirection = Dir;
    OutFovDeg = FMath::Clamp(2.f * FMath::RadiansToDegrees(FMath::Atan((FrameSize.X * 0.5f) / Dist)), MinShotFov, MaxShotFov);
    return true;
}

FPhotoResult APhotoCamera::TakePhoto()
{
    if (!Lens) return FPhotoResult();
    FVector Loc, Dir;
    float Fov;
    const bool bThroughFrame = GetShotView(Loc, Dir, Fov);
    PendingShotLocation = Loc;
    PendingShotDirection = Dir;
    PendingShotFov = Fov;
    bHasPendingShot = true;
    const FPhotoResult Result = Lens->TakePhotoFromWithFov(Loc, Dir, Fov);   // HandleShutter runs inside this
    bHasPendingShot = false;
    UE_LOG(LogPhotoCameraActor, Log, TEXT("%s: %s shot, FOV %.0f"), *GetName(), bThroughFrame ? TEXT("frame finder") : TEXT("hip"), Fov);
    return Result;
}

void APhotoCamera::HoldInFront(USceneComponent* View, const FVector& Offset)
{
    if (!View) return;
    DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    AttachToComponent(View, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
    SetActorRelativeLocation(Offset);
    SetActorRelativeRotation(FRotator::ZeroRotator);
    RefreshCaptureHiding(View->GetOwner());
    SetState(EPhotoCameraState::Held);
    HeldBy = View;
}

// ---- Console: Photo.Hold / Photo.Shoot, to test the frame finder and screen without a headset ----
namespace
{
    UWorld* FindCameraPlayWorld()
    {
        if (!GEngine) return nullptr;
        for (const FWorldContext& Context : GEngine->GetWorldContexts())
        {
            if (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game)
            {
                if (UWorld* W = Context.World()) return W;
            }
        }
        return nullptr;
    }

    APhotoCamera* FindCamera(UWorld* World)
    {
        if (!World) return nullptr;
        TActorIterator<APhotoCamera> It(World);
        return It ? *It : nullptr;
    }
}

static FAutoConsoleCommand GPhotoHoldCommand(
    TEXT("Photo.Hold"),
    TEXT("Photo.Hold [X Y Z]: holds the photo camera in front of the player's view (default 30 0 -6 cm)"),
    FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
    {
        UWorld* World = FindCameraPlayWorld();
        APhotoCamera* Cam = FindCamera(World);
        const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
        APawn* Pawn = PC ? PC->GetPawn() : nullptr;
        USceneComponent* View = Pawn ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr;
        if (!Cam || !View)
        {
            UE_LOG(LogPhotoCameraActor, Warning, TEXT("Photo.Hold: run it while playing with the swim pawn."));
            return;
        }
        FVector Offset(30.f, 0.f, -6.f);
        if (Args.Num() >= 3) Offset = FVector(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]), FCString::Atof(*Args[2]));
        Cam->HoldInFront(View, Offset);
    }));

static FAutoConsoleCommand GPhotoShootCommand(
    TEXT("Photo.Shoot"),
    TEXT("Fires the photo camera's shutter as if its trigger were pressed (frame finder or hip shot)"),
    FConsoleCommandDelegate::CreateLambda([]()
    {
        if (APhotoCamera* Cam = FindCamera(FindCameraPlayWorld())) Cam->TakePhoto();
        else UE_LOG(LogPhotoCameraActor, Warning, TEXT("Photo.Shoot: run it while playing."));
    }));

void APhotoCamera::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    // The lanyard: a camera left floating comes back once the swimmer is far enough away
    if (State == EPhotoCameraState::Floating)
    {
        if (const USceneComponent* Strap = HolsterPoint.Get())
        {
            if (FVector::DistSquared(Strap->GetComponentLocation(), GetActorLocation()) > FMath::Square(LeashDistance))
            {
                UE_LOG(LogPhotoCameraActor, Log, TEXT("%s: past the lanyard, back on the strap"), *GetName());
                Holster();
            }
        }
    }
}

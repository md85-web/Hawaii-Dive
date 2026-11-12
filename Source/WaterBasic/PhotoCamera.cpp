#include "PhotoCamera.h"
#include "PhotoCameraComponent.h"
#include "PhotoCameraSettings.h"
#include "PhotoJournalSubsystem.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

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
}

void APhotoCamera::BeginPlay()
{
    Super::BeginPlay();
    SetupViewfinder();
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

    if (S->ViewfinderMaterial)
    {
        ViewfinderMaterial = UMaterialInstanceDynamic::Create(S->ViewfinderMaterial, this);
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

    CaptureViewfinder();     // one frame so the screen isn't empty before the first grab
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
    if (Result.bOutOfFilm) return;      // nothing was taken: keep the live view

    // Freeze the screen on the photo, then go back to live if it's still in a hand
    StopLiveViewfinder();
    CaptureViewfinder();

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

void APhotoCamera::Grab(USceneComponent* Hand, EControllerHand HandId)
{
    if (!Hand) return;

    // Attach keeping the world transform (no pop on the frame it's grabbed), then settle into the held pose
    DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    AttachToComponent(Hand, FAttachmentTransformRules::KeepWorldTransform);
    SetActorRelativeLocation(HeldOffset);
    SetActorRelativeRotation(HeldRotation);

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

FPhotoResult APhotoCamera::TakePhoto()
{
    return Lens ? Lens->TakePhoto() : FPhotoResult();
}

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

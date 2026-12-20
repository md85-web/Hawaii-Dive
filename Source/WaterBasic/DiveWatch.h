#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "DiveWatch.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTextRenderComponent;
class AFishBase;

UENUM(BlueprintType)
enum class EWatchMode : uint8
{
    Money,         // a subtle $ and the points the player has
    Surface,       // distance to the surface
    FishFinder,    // arrow to a nearby fish; touch the face for the next fish
};

// The dive watch on the left wrist. Replaces the floating wrist text, the right-wrist watch and the compass.
//
// Round face in the gloves' look (dark navy body, cyan accents, dashed segments). Two rings around the screen
// show health (outer) and air (inner). The centre screen has three modes: money, surface and fish finder.
// Touch the cyan crown with a fingertip of the other hand to change mode. In fish finder mode, touching the
// face picks another fish in range; in the other modes it changes mode too. The left trigger (empty hand)
// changes mode as well.
//
// The face, rings, mode dots and fish arrow are drawn by one unlit material (/Game/Materials/M_WatchFace) so they stay
// readable in the dark cave. Only the numbers are 3D text.
//
// Attach to the left hand mesh. +X is the side that faces the viewer, local Z is up on the dial, and the viewer's right is -Y.
UCLASS(ClassGroup = (Swim), meta = (BlueprintSpawnableComponent))
class WATERBASIC_API UDiveWatch : public USceneComponent
{
    GENERATED_BODY()

public:
    UDiveWatch();

    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    UFUNCTION(BlueprintCallable, Category = "Watch")
    void NextMode();

    // Fish finder: lock onto the next-nearest fish in range (wraps to the nearest)
    UFUNCTION(BlueprintCallable, Category = "Watch")
    void NextFish();

    UFUNCTION(BlueprintPure, Category = "Watch")
    EWatchMode GetMode() const { return Mode; }

    // A short message on the lower part of the screen (photo result, a warning). Whatever mode is showing.
    UFUNCTION(BlueprintCallable, Category = "Watch")
    void ShowAlert(const FString& Text, const FColor& Color, float Seconds = 3.f);

    // The pawn tells the watch where the other hand's fingertip is every frame. bHandFree is false while that
    // hand holds the camera or a tool, so carrying gear past the watch never presses it.
    void FeedFinger(const FVector& TipWorld, bool bHandFree);

    // Face radius in cm (the dial's drawn size)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Watch", meta = (Units = "cm"))
    float FaceRadiusCm = 3.6f;

    // How close the fingertip has to get to the crown / face to press (cm)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Watch", meta = (Units = "cm"))
    float CrownTouchRadius = 2.2f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Watch", meta = (Units = "cm"))
    float FaceTouchRadius = 3.6f;

    // How far in front of the glass (and a little behind it) a fingertip counts as touching, in cm
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Watch")
    FVector2D TouchDepthRange = FVector2D(-1.5f, 3.f);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void Build();
    void DestroyParts();
    UStaticMeshComponent* MakePart(UStaticMesh* Mesh, UMaterialInterface* Material, const FVector& Location, const FRotator& Rotation,
                                   const FVector& Scale, const FLinearColor& Color);
    UTextRenderComponent* MakeLabel(const FVector& Location, float Size, const FColor& Color);

    void Refresh();                    // 10 Hz: text, rings, mode dots
    void RefreshFish(float Dt);        // every tick: smooth arrow toward the fish
    void PickTarget(bool bAdvance);
    void ApplyFaceParams();
    void Press(bool bCrown);
    void Pulse();
    // The most urgent message for the caption line (threat, out of air, turn back, a recent alert). False if none.
    bool BuildAlert(FString& OutText, FColor& OutColor) const;

    void SetText(UTextRenderComponent* T, const FString& S, const FColor& C, float Size, float Z);

    UPROPERTY(Transient) TArray<TObjectPtr<UActorComponent>> Parts;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Face;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FaceMID;
    UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> SignText;
    UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> ValueText;
    UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> CaptionText;
    UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> TopText;

    EWatchMode Mode = EWatchMode::Money;

    // Rings and arrow, as sent to the material
    float HealthFrac = 1.f, AirFrac = 1.f;
    FLinearColor HealthColor = FLinearColor(0.1f, 0.85f, 0.35f), AirColor = FLinearColor(0.f, 0.65f, 0.95f);
    float HealthGlow = 1.f, AirGlow = 1.f;
    bool bHealthLow = false, bAirLow = false;
    float ArrowOn = 0.f, ArrowAngle = 0.f, ArrowScale = 1.f;
    bool bFaceDirty = true;

    // Fish finder
    TWeakObjectPtr<AFishBase> Target;
    bool bManualTarget = false;
    float TargetDistCm = 0.f;
    bool bTargetNew = false;
    FString TargetName;
    float SearchTimer = 0.f;
    float Angle = 0.f;
    bool bHasTarget = false;

    // Alerts
    FString AlertText;
    FColor AlertColor = FColor::White;
    double AlertUntil = 0.0;

    // Touch
    bool bHandFree = false;
    FVector TipWorld = FVector::ZeroVector;
    bool bHaveTip = false;
    bool bTipInside = false;       // was in a press zone last frame (latched until it leaves)
    float PressCooldown = 0.f;
    FTimerHandle PulseTimer;

    float RefreshTimer = 0.f;

    UPROPERTY(Transient) TObjectPtr<UStaticMesh> CubeMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> CylinderMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PlaneMesh;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> ColorMaterial;
};

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "DiveGear.generated.h"

class UStaticMeshComponent;
class ASupplyShop;
class UPointLightComponent;
class USpotLightComponent;
class UMaterialParameterCollection;
class UProgressionSubsystem;
class UMaterialInterface;
class UMaterialInstanceDynamic;

// Where gear hangs on the body, as offsets from the chest strap (which is 30 cm under the eyes at reference height).
// A usual VR layout: camera on the chest, flashlight on the left hip, scooter on the right hip, supply slots on the thighs.
namespace DiveGearLayout
{
    inline const FVector TorchClip(-4.f, -26.f, -30.f);     // left hip
    inline const FVector ScooterClip(-4.f, 26.f, -30.f);    // right hip
    inline const FVector CarrySlotRight(2.f, 16.f, -52.f);  // front of the right thigh
    inline const FVector CarrySlotLeft(2.f, -16.f, -52.f);  // front of the left thigh

    // Heights follow the player's size (children, seated players). The spread across the body shrinks much less,
    // so the clips never bunch up together under the chin.
    inline FVector ScaleClip(const FVector& Offset, float Scale)
    {
        const float Across = FMath::Max(Scale, 0.85f);
        return FVector(Offset.X * Across, Offset.Y * Across, Offset.Z * Scale);
    }
}

// A small thing clipped to the diver that a hand can take, use with the trigger, and let go of.
// Letting go always puts it back on its clip, so nothing gets lost in a dark cave.
UCLASS()
class WATERBASIC_API AHandItem : public AActor
{
    GENERATED_BODY()

public:
    AHandItem();

    void SetClip(USceneComponent* InAnchor, const FVector& InOffset);
    // Moves the clip point with the holster scale (the offset is at full size). Held items keep their grip.
    void SetClipScale(float Scale);
    // Where the hand holds it, in the item's own space
    virtual FVector GripPoint() const { return FVector::ZeroVector; }
    bool CanBeGrabbedBy(const USceneComponent* Hand) const;
    void Grab(USceneComponent* Hand, USceneComponent* Aim);
    virtual void Release();
    bool IsHeldBy(const USceneComponent* Hand) const { return Hand && HeldBy.Get() == Hand; }
    bool IsHeld() const { return HeldBy.IsValid(); }

    // Trigger of the holding hand, pulled and let go
    virtual void Use(EControllerHand Hand) {}
    virtual void StopUse() {}
    // Leave it where it is in the water instead of on its clip
    void Float(const FVector& Where);

protected:
    UStaticMeshComponent* AddPart(const TCHAR* Name, const TCHAR* MeshPath, const FVector& Location,
                                  const FRotator& Rotation, const FVector& Scale);
    void Tint(UStaticMeshComponent* Part, const FLinearColor& Color);
    // Puts a modelled tool (vertex-coloured mesh) on the item and hides the primitive stand-ins. False if the mesh isn't there.
    bool UseToolMesh(const TCHAR* MeshPath, const FLinearColor& Tier, const FVector& Offset = FVector::ZeroVector,
                     const FRotator& Rot = FRotator::ZeroRotator, const FVector& Scale = FVector::OneVector);
    // Recolours the tier-tinted parts of the tool (or the primitive stand-ins when there is no modelled mesh)
    void SetTierColor(const FLinearColor& Tier);
    void ShowPrimitives(bool bShow);

public:
    // Upgrade tier colour ramp: stock yellow, middle blue, top purple (Tier 0..MaxTier)
    static FLinearColor TierColor(int32 Tier, int32 MaxTier);
    // Material every tool uses: lit by itself so it keeps its colour in the dark cave
    static UMaterialInterface* ToolMaterial();

protected:
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> ToolMesh;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> ToolMID;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> TierParts;   // primitive parts that take the tier colour when there is no mesh

    UPROPERTY(VisibleAnywhere, Category = "Item")
    TObjectPtr<USceneComponent> Root;

private:
    TWeakObjectPtr<USceneComponent> Anchor;
    TWeakObjectPtr<USceneComponent> HeldBy;
    FVector ClipOffset = FVector::ZeroVector;   // full size
    float ClipScale = 1.f;
};

// Hand-held dive light. The cave rock material is unlit and reads the beam from MPC_CaveLight,
// so this costs no dynamic light.
UCLASS()
class WATERBASIC_API ADiveFlashlight : public AHandItem
{
    GENERATED_BODY()

public:
    ADiveFlashlight();
    virtual void Use(EControllerHand Hand) override { bOn = !bOn; }
    bool IsOn() const { return bOn; }
    void Toggle() { bOn = !bOn; }
    // 0 = stock light, 1 = dive light upgrade, 2 = spotlight (replaces the light): model and colour follow
    void SetTier(int32 InTier);
    int32 GetTier() const { return Tier; }
    // A real spotlight for everything that is lit by the engine (hands, camera, fish, reef, landscape).
    // The cave rock and decor are unlit and light themselves from MPC_CaveLight with the same numbers.
    // Power 0..1 (0 = off), Range in cm, cone as the cosines the cave shader uses (Lo = edge, Hi = full beam).
    void UpdateBeam(float Power, float Range, float ConeLo, float ConeHi);

private:
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<USpotLightComponent> Beam;

    bool bOn = true;
    int32 Tier = -1;
};

// A burning flare: a cartridge tumbling through the water with a white-hot core, licking flames, a soft glow and
// a trail of embers and bubbles. It slows in the water and sticks where it hits.
UCLASS()
class WATERBASIC_API AFlareShot : public AActor
{
    GENERATED_BODY()

public:
    AFlareShot();
    void Launch(const FVector& Direction) { Velocity = Direction * 1400.f; }
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    float GetPower() const;

    UPROPERTY(EditAnywhere, Category = "Flare")
    float BurnSeconds = 25.f;

    // How far the cave rock is lit around it (cm)
    UPROPERTY(EditAnywhere, Category = "Flare")
    float LightRange = 1800.f;

private:
    UStaticMeshComponent* AddShape(UStaticMesh* Mesh, UMaterialInterface* Material, const FLinearColor& Color);
    void UpdateLook(float DeltaSeconds, float Power);

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Casing;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Core;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Halo;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Flames;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Sparks;   // embers and bubbles left behind, reused in turn

    UPROPERTY()
    TObjectPtr<UPointLightComponent> Light;

    struct FSpark { FVector Drift = FVector::ZeroVector; float Age = 100.f; float Life = 1.f; float Size = 2.f; };
    TArray<FSpark> SparkState;
    float SparkTimer = 0.f;
    int32 NextSpark = 0;

    FVector Velocity = FVector::ZeroVector;
    float Age = 0.f;
    bool bStuck = false;
};

// The dive scooter: rides in the equipment slot on your side. Grab it, point it, hold the trigger.
UCLASS()
class WATERBASIC_API ADiveScooter : public AHandItem
{
    GENERATED_BODY()

public:
    ADiveScooter();
    virtual void Use(EControllerHand Hand) override { bThrottle = true; }
    virtual void StopUse() override { bThrottle = false; }
    virtual void Release() override { bThrottle = false; Super::Release(); }
    bool IsRunning() const { return bThrottle && IsHeld(); }
    void SetLook(int32 Level, int32 MaxLevel);

private:
    bool bThrottle = false;
    int32 LookKey = -1;
};

// Something from the supply shop: on the shop counter, in a carry slot, in a hand, or dropped in the water.
UCLASS()
class WATERBASIC_API ASupplyItem : public AHandItem
{
    GENERATED_BODY()

public:
    void Init(FName InItemId);
    virtual void Use(EControllerHand Hand) override;
    virtual void Tick(float DeltaSeconds) override;
    ASupplyItem();
    // The flare gun is held by its pistol grip, everything else by its middle
    virtual FVector GripPoint() const override;

    // Tier colour follows the upgrades owned (flare gun)
    void RefreshLook();

    FName ItemId;
    int32 SlotIndex = INDEX_NONE;   // the carry slot it belongs to (kept while it's in the hand)
    bool bOnShelf = false;          // still for sale
    bool bFresh = false;            // just paid for, still in the hand: putting it back on the counter refunds it
    bool bDropped = false;          // let go in open water: sinks slowly until picked up again
    FTransform ShelfPlace;
    // Shots left in a flare gun, glow sticks left in a pack, and so on (-1 until first used)
    int32 Charges = -1;

private:
    void UseFlareGun(EControllerHand Hand);
    void UseHarpoon(EControllerHand Hand);
    void UseGlowStick(EControllerHand Hand);
    void UseMedKit(EControllerHand Hand);
    void Spend();
    void Buzz(EControllerHand Hand, float Strength, float Seconds);
    float NextShotTime = 0.f;
    int32 LookKey = -1;
};

// The diver's equipment, carried supplies and the cave rules. Added to the swim pawn.
// Console: Torch.Toggle, Inv.Give <ItemId>, Inv.Drop <slot>, Inv.Fire <slot>
UCLASS()
class WATERBASIC_API UDiveGearComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UDiveGearComponent();

    // Dev menu: light every wall around you, whatever the torch does
    static inline bool bDevFullBright = false;

    // Anchor = the pawn's chest strap; equipment and carry slots hang around it
    void Setup(USceneComponent* InAnchor);
    // Slots, slot marks and clips shrink with the holsters (AVRSwimPawn::GetHolsterScale). Called every frame by the pawn.
    void SetHolsterScale(float Scale);
    // Lowest clip point on the strap (the thigh supply slots), used to keep reach points above the floor
    static constexpr float LowestClipOffsetZ = -52.f;

    bool TryGrab(USceneComponent* Hand, USceneComponent* Aim);
    bool TryRelease(const USceneComponent* Hand);
    bool TryUse(const USceneComponent* Hand, EControllerHand HandId);
    bool IsHolding(const USceneComponent* Hand) const;
    void StopUse(const USceneComponent* Hand);
    // True while a held scooter has its trigger down; Direction = where it points
    bool GetScooterThrust(FVector& Direction) const;

    // Desktop testing: get an item for free (equipment is put on), or empty a carry slot
    bool GiveItem(FName ItemId);
    void DropSlot(int32 Slot);

    void ToggleTorch();
    // The menu holds the light dark while it is open (the beam glares on the panel). The torch keeps its own on/off
    // state and its trigger does nothing meanwhile (menu buttons are pressed with the trigger), so it comes back as it was.
    void SetTorchSuppressed(bool bSuppressed) { bTorchSuppressed = bSuppressed; }
    // Where the flashlight beam is, false when it is off
    bool GetTorchBeam(FVector& Position, FVector& Direction) const;
    void UseSlot(int32 Slot);

    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void SpawnShop();
    void UpdateCaveLight();
    void UpdateAir(float DeltaTime);
    void UpdateToolLooks();

    UPROPERTY(Transient)
    TObjectPtr<ADiveFlashlight> Torch;

    bool bTorchSuppressed = false;   // a menu is open: the light stays dark

    UPROPERTY(Transient)
    TArray<TObjectPtr<ASupplyItem>> Items;     // carried, held and dropped items

    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> SlotMarks;   // shown while a hand holds something to stow

    UPROPERTY(Transient)
    TObjectPtr<ADiveScooter> Scooter;

    ASupplyItem* SpawnItem(FName ItemId);
    void UpdateEquipment();
    void SpawnCarried();
    AHandItem* HeldIn(const USceneComponent* Hand) const;
    static FVector SlotOffset(int32 Slot);   // full size, under the chest strap
    float HolsterScale = 1.f;
    FVector SlotLocation(int32 Slot) const;
    bool IsSlotReachable(int32 Slot) const;
    int32 FreeSlotNear(const FVector& Where, float MaxDist) const;
    void Stow(ASupplyItem* Item, int32 Slot);
    void RestockShop();
    void UpdateSlotMarks();

    UPROPERTY(Transient)
    TObjectPtr<ASupplyShop> Shop;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialParameterCollection> CaveLight;

    TWeakObjectPtr<USceneComponent> Anchor;
    FTransform StartTransform;
    float ShopDelay = 0.5f;
    float NoAirSeconds = 0.f;
    int32 ShopBalance = -1;
    bool bInCave = false;
    bool bInHub = false;
};

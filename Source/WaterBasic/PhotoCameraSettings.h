#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PhotoCameraSettings.generated.h"

class UMaterialInterface;
class USoundBase;

// Designer-facing tuning for the underwater camera, like UZoneSettings and UFishSpeciesData.
// Make one in the Content Browser (Miscellaneous > Data Asset > PhotoCameraSettings) and assign it to
// "Photo Camera Settings" on BP_VRSwimPawn. With none assigned, the camera uses these defaults.
UCLASS(BlueprintType)
class WATERBASIC_API UPhotoCameraSettings : public UDataAsset
{
    GENERATED_BODY()

public:
    // ---- Lens ----

    // Full cone angle for "is this fish in the photo". The viewfinder uses it as its horizontal FOV.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lens", meta = (ClampMin = "5.0", ClampMax = "120.0", Units = "deg"))
    float FieldOfViewDeg = 40.f;

    // Fish farther than this don't count (murky water)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lens", meta = (ClampMin = "50.0", Units = "cm"))
    float MaxRange = 800.f;

    // Shortest time between two shots
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lens", meta = (ClampMin = "0.0", Units = "s"))
    float Cooldown = 0.5f;

    // ---- Film ----

    // Shots per dive. 0 = unlimited.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Film", meta = (ClampMin = "0"))
    int32 FilmCount = 24;

    // ---- Viewfinder ----

    // Render target size. Small on purpose: this is a second render of the scene (see stat unit).
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Viewfinder", meta = (ClampMin = "16"))
    FIntPoint ViewfinderResolution = FIntPoint(512, 288);

    // Live preview refresh rate while the camera is held. 0 (default) = no live preview: you aim with the
    // wire frame finder, and the screen only shows the last photo, so there is no second render per frame.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Viewfinder", meta = (ClampMin = "0.0", ClampMax = "90.0", Units = "Hz"))
    float ViewfinderRefreshHz = 0.f;

    // The viewfinder doesn't draw anything beyond this. Cheap win underwater, where you can't see far anyway.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Viewfinder", meta = (ClampMin = "100.0", Units = "cm"))
    float ViewfinderMaxDistance = 3000.f;

    // After the shutter the screen holds the photo this long before going back to live
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Viewfinder", meta = (ClampMin = "0.0", Units = "s"))
    float ReviewSeconds = 0.75f;

    // Unlit material with a Texture Sample Parameter 2D named ViewfinderTextureParameter going into Emissive Color
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Viewfinder")
    TObjectPtr<UMaterialInterface> ViewfinderMaterial = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Viewfinder")
    FName ViewfinderTextureParameter = TEXT("Viewfinder");

    // ---- Feedback ----

    // Played at the camera on every shot
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback")
    TObjectPtr<USoundBase> ShutterSound = nullptr;

    // Played instead when out of film
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback")
    TObjectPtr<USoundBase> EmptySound = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float ShutterHapticAmplitude = 0.8f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Feedback", meta = (ClampMin = "0.0", Units = "s"))
    float ShutterHapticSeconds = 0.12f;
};

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"

class AActor;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UTexture2D;
class UHandTouchPad;

// Small helpers for the world-space boards (hub site board, in-game menu). Everything they make is
// transient and tagged, so an actor can throw its generated parts away and build them again
// (in the editor on every change, and once more at BeginPlay).
namespace DiveUI
{
    // Tag on every generated component
    extern const FName GeneratedTag;

    // Removes every component of Owner tagged GeneratedTag
    void DestroyGenerated(AActor* Owner);

    // A coloured box. Location is its centre, Size in cm (X = depth, Y = width, Z = height).
    // ColorMaterial must have a vector parameter "Color" (the engine's BasicShapeMaterial does).
    UStaticMeshComponent* MakeBox(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                                  const FVector& Location, const FVector& Size, const FLinearColor& Color);

    // A picture facing +X. Location is its centre; Width x Height in cm.
    // PictureMaterial: unlit, a Texture Sample Parameter 2D named TextureParameter into Emissive.
    UStaticMeshComponent* MakePicture(AActor* Owner, USceneComponent* Parent, UStaticMesh* Plane, UMaterialInterface* PictureMaterial,
                                      FName TextureParameter, UTexture2D* Texture, const FVector& Location, float Width, float Height,
                                      const FRotator& PlaneRotation);

    // Text facing +X. Location is the top edge (left, centre or right per HAlign).
    UTextRenderComponent* MakeText(AActor* Owner, USceneComponent* Parent, const FString& Text, const FVector& Location,
                                   float Size, const FColor& Color, EHorizTextAligment HAlign = EHTA_Center);

    // Word-wraps Text to lines of at most MaxChars characters (existing line breaks are kept)
    FString Wrap(const FString& Text, int32 MaxChars);

    // A UHandTouchPad-ready button: dark box, fill bar in front of it, label on top. Returns the pad.
    // Centre = middle of the button's front face area; the box sits behind it (toward -X).
    UHandTouchPad* MakeButton(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                                    const FVector& Centre, float Width, float Height, const FString& IdleText,
                                    const FString& HoldText, float TextSize, float HoldSeconds, const FLinearColor& BaseColor,
                                    const FLinearColor& FillColor);

    // A panel: accent border, dark body (front face at X = 0), and a bright header rule. Width x Height in cm, centred on the parent.
    void MakeFrame(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                   float Width, float Height, const FLinearColor& BodyColor, const FLinearColor& Accent);

    // MakeButton plus a coloured strip on its left edge (an icon-as-colour-block that says what kind of button it is)
    UHandTouchPad* MakeAccentButton(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                                    const FVector& Centre, float Width, float Height, const FString& IdleText,
                                    float TextSize, float HoldSeconds, const FLinearColor& BaseColor,
                                    const FLinearColor& FillColor, const FLinearColor& Accent);

    // A bar meter (2 boxes): dark track with a coloured fill of Fraction (0..1). LeftY = the bar's left edge (+Y is the viewer's left),
    // it grows toward -Y. Z = vertical centre.
    void MakeMeter(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                   float X, float LeftY, float Z, float Width, float Height, float Fraction,
                   const FLinearColor& FillColor, const FLinearColor& TrackColor);
}

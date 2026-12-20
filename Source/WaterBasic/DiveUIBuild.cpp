#include "DiveUIBuild.h"
#include "HandTouchPad.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace DiveUI
{
    const FName GeneratedTag(TEXT("DiveUIGenerated"));

    namespace
    {
        // Transient, tagged, created like construction-script components (so re-running the
        // construction script cleans them up as well), then attached and registered
        template <typename T>
        T* NewPart(AActor* Owner, USceneComponent* Parent)
        {
            T* C = NewObject<T>(Owner, NAME_None, RF_Transient);
            C->CreationMethod = EComponentCreationMethod::UserConstructionScript;
            C->ComponentTags.Add(GeneratedTag);
            C->SetupAttachment(Parent);
            return C;
        }

        void NoCollision(UPrimitiveComponent* P)
        {
            P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            P->SetGenerateOverlapEvents(false);
            P->SetCastShadow(false);
            P->SetCanEverAffectNavigation(false);
        }
    }

    void DestroyGenerated(AActor* Owner)
    {
        if (!Owner) return;
        TInlineComponentArray<UActorComponent*> Components(Owner);
        for (UActorComponent* C : Components)
        {
            if (C && C->ComponentHasTag(GeneratedTag))
            {
                C->DestroyComponent();
            }
        }
    }

    UStaticMeshComponent* MakeBox(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                                  const FVector& Location, const FVector& Size, const FLinearColor& Color)
    {
        UStaticMeshComponent* Box = NewPart<UStaticMeshComponent>(Owner, Parent);
        Box->SetStaticMesh(Cube);
        Box->SetRelativeLocation(Location);
        Box->SetRelativeScale3D(Size / 100.f);   // the engine cube is 100 cm, centred
        NoCollision(Box);
        if (ColorMaterial)
        {
            UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ColorMaterial, Box);
            MID->SetVectorParameterValue(TEXT("Color"), Color);
            Box->SetMaterial(0, MID);
        }
        Box->RegisterComponent();
        return Box;
    }

    UStaticMeshComponent* MakePicture(AActor* Owner, USceneComponent* Parent, UStaticMesh* Plane, UMaterialInterface* PictureMaterial,
                                      FName TextureParameter, UTexture2D* Texture, const FVector& Location, float Width, float Height,
                                      const FRotator& PlaneRotation)
    {
        UStaticMeshComponent* Pic = NewPart<UStaticMeshComponent>(Owner, Parent);
        Pic->SetStaticMesh(Plane);
        Pic->SetRelativeLocation(Location);
        // The engine plane is 100 x 100 facing +Z. Pitched -90 it faces +X, with its X running
        // vertically and its Y horizontally.
        Pic->SetRelativeRotation(PlaneRotation);
        Pic->SetRelativeScale3D(FVector(Height / 100.f, Width / 100.f, 1.f));
        NoCollision(Pic);
        if (PictureMaterial)
        {
            UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(PictureMaterial, Pic);
            if (Texture) MID->SetTextureParameterValue(TextureParameter, Texture);
            Pic->SetMaterial(0, MID);
        }
        Pic->RegisterComponent();
        return Pic;
    }

    UTextRenderComponent* MakeText(AActor* Owner, USceneComponent* Parent, const FString& Text, const FVector& Location,
                                   float Size, const FColor& Color, EHorizTextAligment HAlign)
    {
        UTextRenderComponent* T = NewPart<UTextRenderComponent>(Owner, Parent);
        T->SetRelativeLocation(Location);
        T->SetHorizontalAlignment(HAlign);
        T->SetVerticalAlignment(EVRTA_TextTop);
        T->SetWorldSize(Size);
        T->SetTextRenderColor(Color);
        T->SetText(FText::FromString(Text));
        NoCollision(T);
        T->RegisterComponent();
        return T;
    }

    FString Wrap(const FString& Text, int32 MaxChars)
    {
        if (MaxChars <= 0) return Text;
        TArray<FString> Paragraphs;
        Text.ParseIntoArray(Paragraphs, TEXT("\n"), false);

        TArray<FString> Lines;
        for (const FString& Paragraph : Paragraphs)
        {
            TArray<FString> Words;
            Paragraph.ParseIntoArrayWS(Words);
            FString Line;
            for (const FString& Word : Words)
            {
                if (!Line.IsEmpty() && Line.Len() + 1 + Word.Len() > MaxChars)
                {
                    Lines.Add(Line);
                    Line.Reset();
                }
                Line += Line.IsEmpty() ? Word : TEXT(" ") + Word;
            }
            Lines.Add(Line);       // also keeps blank lines
        }
        return FString::Join(Lines, TEXT("\n"));
    }

    UHandTouchPad* MakeButton(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                              const FVector& Centre, float Width, float Height, const FString& IdleText,
                              const FString& HoldText, float TextSize, float HoldSeconds, const FLinearColor& BaseColor,
                              const FLinearColor& FillColor)
    {
        constexpr float Depth = 3.f;
        // Base box: front face at Centre.X
        MakeBox(Owner, Parent, Cube, ColorMaterial, Centre - FVector(Depth * 0.5f, 0.f, 0.f),
                FVector(Depth, Width, Height), BaseColor);

        // Fill bar, a hair in front of the base, grown by the pad from the left edge (+Y)
        UStaticMeshComponent* Fill = MakeBox(Owner, Parent, Cube, ColorMaterial,
                                             Centre + FVector(0.2f - Depth * 0.5f, 0.f, 0.f),
                                             FVector(Depth, 0.1f, Height - 1.f), FillColor);
        Fill->SetVisibility(false);

        UTextRenderComponent* Label = MakeText(Owner, Parent, IdleText,
                                               Centre + FVector(0.5f, 0.f, TextSize * 0.5f), TextSize, FColor::White);

        UHandTouchPad* Pad = NewPart<UHandTouchPad>(Owner, Parent);
        Pad->SetRelativeLocation(Centre);
        // Reaching through the button counts too: deep box, a little bigger than the button
        Pad->Extent = FVector(12.f, Width * 0.5f + 2.f, Height * 0.5f + 3.f);
        Pad->HoldSeconds = HoldSeconds;
        Pad->RegisterComponent();
        Pad->SetFillBar(Fill, Centre.Y + Width * 0.5f, Width);
        Pad->SetLabel(Label, IdleText, HoldText);
        return Pad;
    }

    void MakeFrame(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                   float Width, float Height, const FLinearColor& BodyColor, const FLinearColor& Accent)
    {
        constexpr float Rim = 1.2f;
        MakeBox(Owner, Parent, Cube, ColorMaterial, FVector(-1.6f, 0.f, 0.f), FVector(2.f, Width + 2.f * Rim, Height + 2.f * Rim), Accent * 0.55f);
        MakeBox(Owner, Parent, Cube, ColorMaterial, FVector(-1.f, 0.f, 0.f), FVector(2.f, Width, Height), BodyColor);
        MakeBox(Owner, Parent, Cube, ColorMaterial, FVector(0.2f, 0.f, Height * 0.5f - 0.6f), FVector(0.6f, Width, 1.2f), Accent);
    }

    UHandTouchPad* MakeAccentButton(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                                    const FVector& Centre, float Width, float Height, const FString& IdleText,
                                    float TextSize, float HoldSeconds, const FLinearColor& BaseColor,
                                    const FLinearColor& FillColor, const FLinearColor& Accent)
    {
        UHandTouchPad* Pad = MakeButton(Owner, Parent, Cube, ColorMaterial, Centre, Width, Height, IdleText, TEXT("..."),
                                        TextSize, HoldSeconds, BaseColor, FillColor);
        MakeBox(Owner, Parent, Cube, ColorMaterial, Centre + FVector(0.4f, Width * 0.5f - 1.3f, 0.f), FVector(0.6f, 2.f, Height - 1.f), Accent);
        return Pad;
    }

    void MakeMeter(AActor* Owner, USceneComponent* Parent, UStaticMesh* Cube, UMaterialInterface* ColorMaterial,
                   float X, float LeftY, float Z, float Width, float Height, float Fraction,
                   const FLinearColor& FillColor, const FLinearColor& TrackColor)
    {
        MakeBox(Owner, Parent, Cube, ColorMaterial, FVector(X, LeftY - Width * 0.5f, Z), FVector(0.5f, Width, Height), TrackColor);
        const float FillWidth = Width * FMath::Clamp(Fraction, 0.f, 1.f);
        if (FillWidth > 0.05f)
        {
            MakeBox(Owner, Parent, Cube, ColorMaterial, FVector(X + 0.3f, LeftY - FillWidth * 0.5f, Z), FVector(0.5f, FillWidth, Height), FillColor);
        }
    }
}

#include "SupplyShop.h"
#include "DiveGear.h"
#include "DiveUIBuild.h"
#include "ProgressionSubsystem.h"
#include "SupplyItems.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ASupplyShop::ASupplyShop()
{
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Mat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    Cube = CubeAsset.Object;
    Color = Mat.Object;
}

void ASupplyShop::BeginPlay()
{
    Super::BeginPlay();
    Refresh();
}

void ASupplyShop::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    for (ASupplyItem* Item : Shelf) if (IsValid(Item)) Item->Destroy();
    Shelf.Reset();
    Super::EndPlay(EndPlayReason);
}

void ASupplyShop::Refresh()
{
    DiveUI::DestroyGenerated(this);
    UProgressionSubsystem* Progress = UProgressionSubsystem::Get(this);
    const FLinearColor Wood(0.09f, 0.05f, 0.02f), Canvas(0.25f, 0.04f, 0.03f), Panel(0.01f, 0.025f, 0.05f);
    auto Box = [this](const FVector& At, const FVector& Size, const FLinearColor& C) { DiveUI::MakeBox(this, Root, Cube, Color, At, Size, C); };

    // Stall: back panel, counter at waist height, two posts and an awning
    Box(FVector(-20.f, 0.f, 150.f), FVector(3.f, 290.f, 120.f), Panel);
    Box(FVector(8.f, 0.f, 90.f), FVector(44.f, 294.f, 5.f), Wood);
    for (const float Side : { 1.f, -1.f }) Box(FVector(-16.f, Side * 148.f, 115.f), FVector(7.f, 7.f, 230.f), Wood);
    Box(FVector(6.f, 0.f, 232.f), FVector(60.f, 312.f, 5.f), Canvas);

    DiveUI::MakeText(this, Root, TEXT("DIVE SHOP"), FVector(-17.f, 0.f, 206.f), 12.f, FColor(255, 205, 120));
    DiveUI::MakeText(this, Root, TEXT("Pick something up to buy it.\nPut it back to get your points back."),
                     FVector(-17.f, 0.f, 190.f), 6.f, FColor(190, 240, 255));
    DiveUI::MakeText(this, Root, FString::Printf(TEXT("You have %s points      Backpack spots: %d of %d"),
                     *FText::AsNumber(Progress ? Progress->GetBalance() : 0).ToString(),
                     Progress ? Progress->GetUsedSlots() : 0, Progress ? Progress->GetOpenSlotCount() : 2),
                     FVector(-17.f, 0.f, 170.f), 5.f, FColor(255, 215, 130));

    const TArray<FSupplyItem>& Items = SupplyItems::All();
    for (int32 i = 0; i < Items.Num(); ++i)
    {
        const FSupplyItem& Info = Items[i];
        const float Y = (Items.Num() - 1) * 15.f - i * 30.f;   // centred on the counter
        FString Name = Info.Name;
        FString Tag = TEXT("Coming soon");
        bool bWanted = false, bAfford = false;
        if (Info.bForSale && Progress)
        {
            Name = Progress->GetShopName(Info.Id);
            const FString Block = Progress->GetShopBlock(Info.Id);   // "owned", "needs Fins 1", ...
            const int32 Cost = Progress->GetShopCost(Info.Id);
            FString Reason = Block;
            if (Reason.Equals(TEXT("owned"), ESearchCase::IgnoreCase)) Reason = TEXT("You have it!");
            else if (Reason.RemoveFromStart(TEXT("needs "), ESearchCase::IgnoreCase)) Reason = FString::Printf(TEXT("Get %s first"), *Reason);
            Tag = Block.IsEmpty() ? FString::Printf(TEXT("%d points"), Cost) : Reason;
            bWanted = Block.IsEmpty();
            bAfford = bWanted && Progress->GetBalance() >= Cost;
        }
        DiveUI::MakeText(this, Root, FString::Printf(TEXT("%s\n%s"), *DiveUI::Wrap(Name, 11), *DiveUI::Wrap(Tag, 11)), FVector(-17.f, Y, 156.f), 4.2f,
                         bAfford ? FColor(130, 255, 170) : (bWanted ? FColor(255, 150, 125) : FColor(185, 190, 196)));

        // Put an item out if there should be one and there isn't
        const int32 At = Shelf.IndexOfByPredicate([&Info](const TObjectPtr<ASupplyItem>& S) { return IsValid(S) && S->ItemId == Info.Id; });
        if (bWanted && At == INDEX_NONE && !Pending.Contains(Info.Id))
        {
            const FTransform Spot(GetActorRotation(), GetActorTransform().TransformPosition(FVector(14.f, Y, 108.f)));
            if (ASupplyItem* Item = GetWorld()->SpawnActor<ASupplyItem>(ASupplyItem::StaticClass(), Spot))
            {
                Item->Init(Info.Id);
                Item->bOnShelf = true;
                Item->SetActorTransform(Spot);
                Shelf.Add(Item);
            }
        }
        else if (!bWanted && At != INDEX_NONE)
        {
            Shelf[At]->Destroy();
            Shelf.RemoveAt(At);
        }
    }
}

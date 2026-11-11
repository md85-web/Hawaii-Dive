#include "HabitatPoints.h"
#include "GameFramework/Actor.h"

#if WITH_EDITOR
#include "PCGComponent.h"
#include "PCGData.h"
#include "Data/PCGBasePointData.h"
#endif

FString HabitatPoints::HabitatName(EFishHabitat Habitat)
{
    return StaticEnum<EFishHabitat>()->GetNameStringByValue(static_cast<int64>(Habitat));
}

#if WITH_EDITOR
bool HabitatPoints::ReadFromPCG(const AActor* PCGSource, FName OutputPin, FHabitatPointRead& Out)
{
    Out = FHabitatPointRead();

    if (!PCGSource)
    {
        Out.Error = TEXT("Bake failed: set PCG Source to your PCG volume");
        return false;
    }

    const UPCGComponent* PCG = PCGSource->FindComponentByClass<UPCGComponent>();
    if (!PCG)
    {
        Out.Error = FString::Printf(TEXT("Bake failed: %s has no PCG component"), *PCGSource->GetName());
        return false;
    }

    const UEnum* HabitatEnum = StaticEnum<EFishHabitat>();

    const TArray<FPCGTaggedData> Inputs = PCG->GetGeneratedGraphOutput().GetInputsByPin(OutputPin);
    for (const FPCGTaggedData& Tagged : Inputs)
    {
        const UPCGBasePointData* PointData = Cast<UPCGBasePointData>(Tagged.Data);
        if (!PointData) continue;
        ++Out.DataCount;

        // Which habitat is this data? The first tag that matches an EFishHabitat name.
        int64 HabitatValue = INDEX_NONE;
        for (const FString& Tag : Tagged.Tags)
        {
            HabitatValue = HabitatEnum->GetValueByNameString(Tag);
            if (HabitatValue != INDEX_NONE) break;
        }
        if (HabitatValue == INDEX_NONE)
        {
            Out.Untagged += PointData->GetNumPoints();
            continue;
        }
        const EFishHabitat Habitat = static_cast<EFishHabitat>(HabitatValue);

        Out.Points.Reserve(Out.Points.Num() + PointData->GetNumPoints());
        for (const FTransform& Transform : PointData->GetConstTransformValueRange())
        {
            FFishSpawnPoint& P = Out.Points.AddDefaulted_GetRef();
            P.Location = Transform.GetLocation();
            P.Habitat = Habitat;
        }
    }
    return true;
}
#endif

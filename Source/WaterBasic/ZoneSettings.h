#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ZoneSettings.generated.h"

UCLASS(BlueprintType)
class WATERBASIC_API UZoneSettings : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
    FName ZoneName = TEXT("Zone");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
    FLinearColor DebugColor = FLinearColor(0.f, 0.8f, 1.f);

    // 0 = no drag. Higher = more resistance.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone", meta = (ClampMin = "0.0"))
    float DragCoefficient = 0.f;
};

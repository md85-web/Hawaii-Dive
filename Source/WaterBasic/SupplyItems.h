#pragma once
#include "CoreMinimal.h"

// AirTank, like fins and the scooter, is priced by its next tier in the skill tree.
// Where a piece of equipment goes on the diver. None = a supply you carry in a carry slot.
enum class EGearSlot : uint8 { None, Fins, Equipment, Tank, Upgrade };   // Upgrade: bought once, applied at once

// Everything the dive supply shop sells. To add a supply (harpoon, glow stick, med kit...), set bForSale = true on its
// row, give it a shape in ASupplyItem::Init and, if it does something on the trigger, a case in ASupplyItem::Use.
struct FSupplyItem
{
    FName Id;
    const TCHAR* Name;
    int32 Cost;             // fins and scooter: ignored, their price is the next tier in the skill tree
    EGearSlot Slot;
    bool bForSale;
};

namespace SupplyItems
{
    inline const FName FlareGun(TEXT("FlareGun"));
    inline const FName Fins(TEXT("Fins"));
    inline const FName Scooter(TEXT("Scooter"));
    inline const FName AirTank(TEXT("AirTank"));
    inline const FName TorchUpgrade(TEXT("TorchUpgrade"));
    inline const FName Spotlight(TEXT("Spotlight"));
    inline const FName FlareUpgrade(TEXT("FlareUpgrade"));
    inline const FName GlowStick(TEXT("GlowStick"));
    inline const FName Harpoon(TEXT("Harpoon"));
    inline const FName MedKit(TEXT("MedKit"));

    // Carry slots: one on the front of each thigh (DiveGearLayout in DiveGear.h)
    constexpr int32 NumCarrySlots = 2;

    inline const TArray<FSupplyItem>& All()
    {
        static const TArray<FSupplyItem> Items = {
            { FName(TEXT("FlareGun")),     TEXT("Flare gun"),            750,  EGearSlot::None,      true  },
            { FName(TEXT("FlareUpgrade")), TEXT("Flare gun upgrade"),    900,  EGearSlot::Upgrade,   true  },
            { FName(TEXT("TorchUpgrade")), TEXT("Dive light upgrade"),   1200, EGearSlot::Upgrade,   true  },
            { FName(TEXT("Spotlight")),    TEXT("Spotlight"),            3600, EGearSlot::Upgrade,   true  },
            { FName(TEXT("GlowStick")),    TEXT("Glow sticks x4"),       300,  EGearSlot::None,      true  },
            { FName(TEXT("Harpoon")),      TEXT("Harpoon gun"),          1800, EGearSlot::None,      true  },
            { FName(TEXT("Fins")),         TEXT("Fins"),                 0,    EGearSlot::Fins,      true  },
            { FName(TEXT("Scooter")),      TEXT("Scooter"),              0,    EGearSlot::Equipment, true  },
            { FName(TEXT("AirTank")),      TEXT("Air tank"),             0,    EGearSlot::Tank,      true  },
            { FName(TEXT("MedKit")),       TEXT("Med kit"),              600,  EGearSlot::None,      true  },
        };
        return Items;
    }

    inline const FSupplyItem* Find(FName Id)
    {
        return All().FindByPredicate([Id](const FSupplyItem& I) { return I.Id == Id; });
    }
}

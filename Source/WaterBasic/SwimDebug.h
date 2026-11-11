#pragma once

#include "CoreMinimal.h"

// One master switch for ALL swimming / water debug output (drawn shapes and on-screen text).
//
//   Console:  Swim.Debug 0     off
//             Swim.Debug 1     on  (default in the editor; packaged builds start with 0)
//
// Shipping builds compile it all out. Anything that wants to draw debug info asks
// SwimDebug::IsEnabled() instead of owning its own bool.
namespace SwimDebug
{
    // On-screen message keys. One number per readout so messages replace themselves
    // instead of stacking. Keep them unique here, not scattered through the classes.
    namespace MsgKey
    {
        // 1 was UDepthComponent (Part 1, removed); left unused so other keys keep their numbers
        constexpr int32 Zone       = 2;   // UZoneSubsystem
        constexpr int32 Underwater = 3;   // UWaterAtmosphereSubsystem: blend line (was AUnderwaterSensor)
        constexpr int32 Swim       = 4;   // USwimMovementComponent state line
        constexpr int32 Pulse      = 5;   // swim test pulse results (always shown, they are a command's answer)
        constexpr int32 WaterFog   = 6;   // UWaterAtmosphereSubsystem: zone / depth / visibility line
        constexpr int32 Habitat    = 7;   // UWaterAtmosphereSubsystem: habitat mix line
        constexpr int32 Any        = -1;  // one-off messages that should just append
    }

#if UE_BUILD_SHIPPING
    inline bool IsEnabled() { return false; }
    inline void Screen(int32, const FColor&, const FString&, float = 0.f) {}
    inline FSimpleMulticastDelegate& OnChanged() { static FSimpleMulticastDelegate Never; return Never; }
#else
    bool IsEnabled();

    // Fires whenever Swim.Debug is changed, so things can switch their debug work on/off once
    // instead of asking IsEnabled() every frame
    FSimpleMulticastDelegate& OnChanged();

    // On-screen text, shown only while the master switch is on. Seconds = 0 means "this frame only".
    void Screen(int32 Key, const FColor& Color, const FString& Text, float Seconds = 0.f);
#endif
}

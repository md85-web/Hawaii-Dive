#include "SwimDebug.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING

FSimpleMulticastDelegate& SwimDebug::OnChanged()
{
    static FSimpleMulticastDelegate Delegate;   // function-local static: exists before anything binds to it
    return Delegate;
}

// On by default in the editor, off by default in packaged builds, so an exhibit build never starts
// with debug lines and labels showing (typing Swim.Debug 1 in a development build still turns it on)
static TAutoConsoleVariable<int32> CVarSwimDebug(
    TEXT("Swim.Debug"),
    WITH_EDITOR ? 1 : 0,
    TEXT("Master switch for swimming/water debug drawing and on-screen text.\n")
    TEXT("0 = off, 1 = on. Default: on in the editor, off in packaged builds."),
    FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { SwimDebug::OnChanged().Broadcast(); }),
    ECVF_Default);

bool SwimDebug::IsEnabled()
{
    return CVarSwimDebug.GetValueOnAnyThread() != 0;
}

void SwimDebug::Screen(int32 Key, const FColor& Color, const FString& Text, float Seconds)
{
    if (GEngine && IsEnabled())
    {
        GEngine->AddOnScreenDebugMessage(Key, Seconds, Color, Text);
    }
}

#endif

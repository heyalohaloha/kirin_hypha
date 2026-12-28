#import <AppKit/AppKit.h>
#include <chrono>
#include <memory>
#include "PostHelperMacBundleInspection.h"

namespace hypha::app_compare
{
#if defined (__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0
API_AVAILABLE(macos(14.0)) static void yieldToHelperBundle() noexcept
{
    @autoreleasepool {
        if (NSApp != nil && NSApp.isActive)
            [NSApp yieldActivationToApplicationWithBundleIdentifier:@"com.kirinmastering.hypha.apphelper"];
    }
}
#endif

// Called on the host main thread when the user asks to choose an app, before
// the worker may start the helper, so the yield precedes the helper's activate.
void yieldPostHelperActivationNow() noexcept
{
#if defined (__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0
    if (@available(macOS 14.0, *))
        if ([NSThread isMainThread]) yieldToHelperBundle();
#endif
}

// Called by the product worker right after it spawned the helper for the
// user's explicit APP start. It never waits for the host's main thread: a busy
// or closing host must not stall its own teardown or eat the hello deadline.
// The helper may not have created its NSApplication yet, so the yield names
// the verified helper bundle instead of a running instance. A main thread that
// reaches the request later than the hello window drops it, so it cannot yield
// on a later, unrelated activation.
void yieldPostHelperActivation() noexcept
{
#if defined (__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0
    if (@available(macOS 14.0, *))
    {
        const auto requested = std::chrono::steady_clock::now();
        dispatch_async(dispatch_get_main_queue(), ^{
            if (std::chrono::steady_clock::now() - requested <= std::chrono::milliseconds(1500))
                yieldToHelperBundle();
        });
    }
#endif
}
// This request is sent only on a new explicit click to an authenticated,
// unpicked child. Revalidate its exact birth before foregrounding. Never
// choose audio, create a new child, request permission or restart capture.
void bringPostHelperPickerForward(PostHelperSpawnIdentity child, std::weak_ptr<const bool> live) noexcept
{
    const auto requested = std::chrono::steady_clock::now();
    dispatch_async(dispatch_get_main_queue(), ^{
        @autoreleasepool {
            if (live.expired() || std::chrono::steady_clock::now() - requested > std::chrono::milliseconds(1500))
                return;
            const auto current = readPostHelperSpawnIdentity(child.pid);
            if (child.pid <= 1 || current.pid != child.pid || current.birthSeconds != child.birthSeconds
                || current.birthMicros != child.birthMicros || live.expired()) return;
            NSRunningApplication* app = [NSRunningApplication runningApplicationWithProcessIdentifier:child.pid];
            if (live.expired() || app == nil || app.terminated
                || ![app.bundleIdentifier isEqualToString:@"com.kirinmastering.hypha.apphelper"]) return;
            [app activateWithOptions:NSApplicationActivateAllWindows];
        }
    });
}

}

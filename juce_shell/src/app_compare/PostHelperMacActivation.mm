#import <AppKit/AppKit.h>
#include <chrono>

namespace hypha::app_compare
{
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
            if (std::chrono::steady_clock::now() - requested > std::chrono::milliseconds(1500))
                return;
            @autoreleasepool {
                if (NSApp != nil && NSApp.isActive)
                    [NSApp yieldActivationToApplicationWithBundleIdentifier:@"com.kirinmastering.hypha.apphelper"];
            }
        });
    }
#endif
}
}

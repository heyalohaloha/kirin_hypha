#import <AppKit/AppKit.h>
#include <atomic>
#include <memory>

namespace hypha::app_compare
{
// Called only by the product worker for an explicit chooser request. A timed
// out main-queue block is cancelled so it cannot yield on a later user action.
bool yieldPostHelperActivation(int pid) noexcept
{
#if defined (__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0
    if (@available(macOS 14.0, *))
    {
        auto state = std::make_shared<std::atomic<int>>(0); // pending, running, cancelled
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        dispatch_async(dispatch_get_main_queue(), ^{
            int pending = 0;
            if (state->compare_exchange_strong(pending, 1))
            {
                @autoreleasepool {
                    NSRunningApplication* helper = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
                    if (helper != nil && NSApp.isActive)
                        [NSApp yieldActivationToApplication:helper];
                }
            }
            dispatch_semaphore_signal(done);
        });
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) != 0)
        {
            int pending = 0;
            if (state->compare_exchange_strong(pending, 2)) return false;
            dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        }
    }
#else
    (void) pid;
#endif
    return true;
}
}

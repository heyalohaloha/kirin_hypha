#pragma once

#include "HelperProductControlLifetime.h"
#include "HelperProductEntry.h"

namespace hypha::app_compare::mac
{
// Only the product target holding the native audio owner can supply this
// receiver. Neither the QA delegate nor an absent provider may advertise
// readiness. The child alone drives AppKit; the host never fabricates clicks.
class HelperProductAppReceiver final : public ProductControlReceiver
{
public:
    explicit HelperProductAppReceiver(ProductNativeAudioOwner& nativeOwner) noexcept
        : native(nativeOwner) {}
    HelperProductAppReceiver(const HelperProductAppReceiver&) = delete;
    HelperProductAppReceiver& operator=(const HelperProductAppReceiver&) = delete;

    bool canAcceptPrivateControl() const noexcept override
    {
        return ! used && [NSThread isMainThread] && ::getppid() > 1
            && native.productEntryAvailable();
    }

    int runAuthenticatedControl(int fd, PostHelperHello offer) noexcept override
    {
        constexpr int unavailable = 78;
        const auto parent = ::getppid();
        if (! canAcceptPrivateControl() || ! HelperLive::validEndpoint(fd, parent)
            || offer.kind != PostHelperHelloKind::offer || ! allowedPostHelperHello(offer)
            || ! native.readyToTry(offer.epoch))
            return unavailable;
        used = true;

        @autoreleasepool {
            auto* application = [NSApplication sharedApplication];
            if (application == nil)
                return unavailable;
            [application setActivationPolicy:NSApplicationActivationPolicyAccessory];
            auto* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 420, 125)
                styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView)
                backing:NSBackingStoreBuffered defer:NO];
            if (window == nil)
                return unavailable;
            window.title = @"";
            window.titlebarAppearsTransparent = YES;
            window.titleVisibility = NSWindowTitleHidden;
            window.releasedWhenClosed = NO;

            {
                HelperProductControlLifetime lifetime(fd, parent, offer, native);
                if (! lifetime.show(window, true))
                {
                    [window close];
                    return unavailable;
                }
                [window center];
                [window makeKeyAndOrderFront:nil];
                // Closing the picker cancels. After confirmation the control
                // channel owns the lifetime even though the window is hidden.
                bool hiddenAfterChoice = false, capturing = false;
                while (hiddenAfterChoice || window.isVisible)
                {
                    @autoreleasepool {
                        if (auto* event = [application nextEventMatchingMask:NSEventMaskAny
                            untilDate:[NSDate dateWithTimeIntervalSinceNow:(capturing ? 0.001 : 0.01)]
                            inMode:NSDefaultRunLoopMode dequeue:YES])
                            [application sendEvent:event];
                        if (! hiddenAfterChoice && ! window.isVisible) break;
                        const auto phase = lifetime.service();
                        if (phase == HelperProductControlLifetime::Phase::ended) break;
                        capturing = phase == HelperProductControlLifetime::Phase::capturing;
                        if (! hiddenAfterChoice && lifetime.selectionReported())
                        {
                            hiddenAfterChoice = true;
                            [window orderOut:nil];
                        }
                        [application updateWindows];
                    }
                }
                lifetime.stop();
                retireProductPicker(window);
            }
            [window close];
        }
        return 0;
    }

private:
    ProductNativeAudioOwner& native;
    bool used = false;
};
}

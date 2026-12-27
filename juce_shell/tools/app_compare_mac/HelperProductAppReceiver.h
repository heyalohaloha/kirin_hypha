#pragma once

#include "HelperProductControlLifetime.h"
#include "HelperProductEntry.h"
#import <CoreGraphics/CoreGraphics.h>
#include <algorithm>

namespace hypha::app_compare::mac
{
// Choose the display covering the frontmost on-screen window of the
// authenticated host. CG window/display rectangles share a coordinate space;
// use AppKit's frame only for final window placement.
inline NSScreen* pickerHostScreen(pid_t authenticatedParent)
{
    if (authenticatedParent <= 1 || authenticatedParent != ::getppid()) return nil;
    NSArray* windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary* info in windows)
    {
        NSNumber* pid = info[(__bridge NSString*) kCGWindowOwnerPID];
        NSNumber* layer = info[(__bridge NSString*) kCGWindowLayer];
        if (pid.intValue != authenticatedParent || !layer || layer.intValue != 0) continue;
        NSDictionary* bounds = info[(__bridge NSString*) kCGWindowBounds];
        CGRect host {};
        if (!bounds || !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)bounds, &host)
            || CGRectIsEmpty(host)) continue;
        NSScreen* best = nil;
        CGFloat area = 0;
        for (NSScreen* screen in NSScreen.screens)
        {
            NSNumber* display = screen.deviceDescription[@"NSScreenNumber"];
            if (!display) continue;
            const auto overlap = CGRectIntersection(host, CGDisplayBounds(display.unsignedIntValue));
            if (CGRectIsNull(overlap) || CGRectIsEmpty(overlap)) continue;
            const auto covered = overlap.size.width * overlap.size.height;
            if (covered > area) { best = screen; area = covered; }
        }
        if (best) return best;
    }
    return nil;
}

inline void positionHostPicker(NSWindow* window, pid_t authenticatedParent)
{
    NSScreen* screen = pickerHostScreen(authenticatedParent);
    if (!screen) { [window center]; return; }
    const auto visible = screen.visibleFrame;
    const auto size = window.frame.size;
    [window setFrameOrigin:NSMakePoint(visible.origin.x + std::max<CGFloat>(0, (visible.size.width - size.width) / 2),
                                      visible.origin.y + std::max<CGFloat>(0, (visible.size.height - size.height) / 2))];
}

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
            // This authenticated accessory runs a bounded event pump rather
            // than -run. Establish AppKit launch state (including AX) first.
            // Lifetime, peer checks and the existing product event pump stay unchanged.
            [application finishLaunching];
            // The picker is hidden once an app is chosen. Without this, macOS may
            // nap the windowless helper and hold its sender past the live audio.
            const id<NSObject> liveAudio = [NSProcessInfo.processInfo
                beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                                  reason:@"Hypha APP comparison"];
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
                // Only after the authenticated chooser is ready. Remember
                // the host to restore only if it was actually frontmost.
                NSRunningApplication* prior = NSWorkspace.sharedWorkspace.frontmostApplication;
                const bool restoreHost = prior.processIdentifier == parent;
                positionHostPicker(window, parent);
                window.level = NSFloatingWindowLevel;
                // An older SDK has no -activate declaration; the runtime
                // branch stays the same where the SDK can name it.
               #if defined (__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0
                if (@available(macOS 14.0, *))
                    [application activate];
                else
               #endif
                    [application activateIgnoringOtherApps:YES];
                [window makeKeyAndOrderFront:nil];
                if (auto* initial = window.initialFirstResponder)
                    if ([window makeFirstResponder:initial] && [initial isKindOfClass:NSView.class])
                    {
                        auto* initialView = (NSView*)initial;
                        [initialView scrollRectToVisible:initialView.bounds];
                    }
                [window orderFrontRegardless];
                if (! lifetime.reportPickerShown(window.isVisible)) { [window close]; return unavailable; }
                const auto hidePicker = [&] {
                    const bool mayRestore = restoreHost && application.isActive
                        && ::getppid() == parent && !prior.terminated;
                    [window orderOut:nil];
                    if (mayRestore) [prior activateWithOptions:NSApplicationActivateIgnoringOtherApps];
                };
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
                            hidePicker();
                        }
                        [application updateWindows];
                    }
                }
                lifetime.stop();
                retireProductPicker(window);
                if (window.isVisible) hidePicker();
            }
            [window close];
            [NSProcessInfo.processInfo endActivity:liveAudio];
        }
        return 0;
    }

private:
    ProductNativeAudioOwner& native;
    bool used = false;
};
}

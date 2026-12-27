#include "../tools/app_compare_mac/ProductPickerSheet.h"
#include "../src/app_compare/PostAppReplacementOffer.h"
#include "../src/app_compare/PostHelperRefCommands.h"
#include "AppCompareRefFixture.h"
#include <cmath>
#include <cstdio>

static int runPickerContract()
{
    @autoreleasepool {
        // Local fake rows, no enumeration, authorization, sound, app activation or IPC.
        [NSApplication sharedApplication];
        auto* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 420, 125)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        auto* action = [KirinHyphaPickerAction new];
        action.panel = window;
        __block NSInteger chosen = 0;
        action.finish = ^(NSInteger tag) { chosen = tag; };
        NSButton* cancel = nil;
        window.contentView = hypha::app_compare::mac::productPickerContent(
            {{@"First", nil, false}, {@"Second", nil, true}, {@"Third", nil, false}}, action, &cancel);
        NSTextField* heading = nil;
        NSScrollView* appList = nil;
        for (NSView* item in window.contentView.subviews)
        {
            if ([item isKindOfClass:NSTextField.class]) heading = (NSTextField*) item;
            if ([item isKindOfClass:NSScrollView.class]) appList = (NSScrollView*) item;
        }
        if (!heading || !appList || heading.alignment != NSTextAlignmentCenter
            || std::abs(NSMidX(heading.frame) - NSMidX(appList.frame)) > 0.5
            || NSMaxY(appList.frame) >= NSMinY(heading.frame)) return 8;
        NSButton* first = action.keys[0];
        NSButton* playing = action.keys[1];
        NSButton* third = action.keys[2];
        if (!cancel || action.keys.count != 4 || action.initialRow != playing
            || ![[playing accessibilityRole] isEqualToString:NSAccessibilityButtonRole]
            || ![[playing accessibilityLabel] containsString:NSLocalizedString(@"Audio output active", nil)]
            || ![[first accessibilityLabel] isEqualToString:@"First"]) return 1;
        const auto press = ^NSEvent*(unichar ch) {
            auto* key = [NSString stringWithCharacters:&ch length:1];
            return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
                timestamp:0 windowNumber:window.windowNumber context:nil characters:key
                charactersIgnoringModifiers:key isARepeat:NO keyCode:0];
        };
        if (![window makeFirstResponder:playing]
            || ![action dispatchKey:press(NSDownArrowFunctionKey) sender:playing]
            || window.firstResponder != third || chosen != 0) return 2;
        if (![action dispatchKey:press('\r') sender:third] || chosen != 3) return 3;
        action.finish = ^(NSInteger tag) { chosen = tag; };
        if (![first accessibilityPerformPress] || chosen != 1) return 4;
        action.finish = ^(NSInteger tag) { chosen = tag; };
        if (![action dispatchKey:press(0x1b) sender:first] || chosen != -1) return 5;
        if ([action dispatchKey:press('\r') sender:first]) return 6;
        // Real cancellation events go through the product command state machine.
        // An active choice ignores a late cancel. A choosing lifetime must retire.
        namespace app = hypha::app_compare;
        namespace f = hypha::tests::app_ref;
        using Action = app::PostAppAction;
        using Event = app::PostHelperLifecycle::Event;
        using Phase = app::PostHelperLifecycle::Phase;
        const auto verified = app::PostHelperBundleAdmission::verified;
        app::PostHelperRefCommands owner;
        const app::PostHelperRefCommands::SourceEvidence source {42, 7, 1, true, true};
        owner.request (Action::choose, f::epoch, verified);
        owner.observe (f::epoch, Event::helloVerified);
        owner.observeChoice (f::epoch, source);
        owner.request (Action::start, f::epoch, verified);
        app::RefOutput route;
        if (! f::arm (route, 1000)) return 17;
        owner.observeCaptureReady (f::epoch, source, app::PostHelperRefCommands::CaptureAdmission::userPermitted, true);
        route.select (true);
        const auto render = [&](unsigned seq) {
            float l[f::frames] {}, r[f::frames] {};
            float* pcm[] {l, r};
            return f::push (route, seq, 1000) && route.render (pcm, 2, f::frames, 48000, 1000,
                {true, false, false, false, false, 0}, [] {}) && l[0] > 0.f && r[0] < 0.f;
        };
        // The App fades in only after its delay line has filled (B-12715): A passes until then.
        unsigned sent = 0;
        bool audible = false;
        while (! audible && sent < 16) audible = render (++sent);
        if (! audible) return 18;
        owner.observeAudioOutput (route.observedOutputEpoch(), true);
        const auto revision = route.matchFactsRevision();
        for (int method = 0; method < 3; ++method)
        {
            app::PostHelperRefCommands picker;
            picker.request (Action::choose, f::epoch + 1, verified);
            picker.observe (f::epoch + 1, Event::helloVerified);
            auto* pending = &picker;
            auto* current = &owner;
            __block bool retired = false;
            action.finish = ^(NSInteger tag) {
                if (tag != -1) return;
                retired = pending->observeChoiceCancelled (f::epoch + 1).effect.phase == Phase::retiring;
                current->observeChoiceCancelled (f::epoch);
            };
            if (method == 0) [cancel performClick:nil];
            else if (method == 1) [cancel accessibilityPerformPress];
            else [action dispatchKey:press(0x1b) sender:playing];
            if (! retired || ! owner.listening() || ! render (++sent)
                || ! route.wantsApp() || route.matchPercent() != 100 || route.outputSilenced()
                || route.matchFactsRevision() != revision || route.observedOutputEpoch() != f::epoch) return 19;
        }
        using Offer = hypha::app_compare::PostAppReplacementOffer;
        const Offer shown {19,42};
        __block Offer live = shown;
        __block int committed = 0;
        __block NSInteger last = 0;
        const auto presentDecision = ^{
            action.finish = ^(NSInteger tag) {
                last = tag;
                if (shown.matches (live) && shown.row (static_cast<int> (tag), 3)) ++committed;
            };
        };
        presentDecision();
        [cancel performClick:nil];
        if (last != -1 || committed != 0 || action.finish != nil) return 9;
        presentDecision();
        if (![cancel accessibilityPerformPress] || last != -1 || committed != 0) return 10;
        presentDecision();
        if (![action dispatchKey:press(0x1b) sender:playing] || last != -1 || committed != 0) return 11;
        presentDecision();
        first.tag = 4; // a nonrow result is never a change request
        if (![first accessibilityPerformPress] || last != 4 || committed != 0) return 12;
        first.tag = 1;
        live = Offer {20,42};
        presentDecision();
        [first performClick:nil];
        if (last != 1 || committed != 0) return 13;
        live = Offer {};
        presentDecision();
        if (![action dispatchKey:press('\r') sender:playing] || last != 2 || committed != 0) return 14;
        live = shown;
        presentDecision();
        [playing performClick:nil];
        if (last != 2 || committed != 1) return 15;
        [playing performClick:nil];
        if (committed != 1) return 16;
        window.contentView = hypha::app_compare::mac::productPickerContent({}, action, &cancel);
        if (action.keys.count != 1 || action.initialRow != cancel) return 7;
        [window close];
        return 0;
    }
}

int main()
{
    // Name the refused step: a bare exit code left the full run's log empty.
    const int refused = runPickerContract();
    if (refused != 0) std::fprintf (stderr, "app picker accessibility: refused at step %d\n", refused);
    return refused;
}

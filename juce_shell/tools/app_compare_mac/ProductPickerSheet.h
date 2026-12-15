#pragma once

#include "ProductPickerRows.h"
#include <functional>
#include <memory>
#include <utility>

// NSButton's target is weak. The sheet completion keeps this one-shot
// target alive, not the helper's control owner or a previous sheet.
@interface KirinHyphaPickerAction : NSObject
@property(nonatomic, weak) NSWindow* panel;
@property(nonatomic) NSInteger clicked;
- (void)choose:(NSButton*)sender;
@end

// HelperTarget.cmake: one definition in the native-admission object when
// linked, or in the standalone helper TU when built without that target.
#if !defined(HYPHA_APP_NATIVE_ADMISSION_TARGET)
@implementation KirinHyphaPickerAction
- (void)choose:(NSButton*)sender
{
    NSWindow* sheet = self.panel;
    NSWindow* parent = sheet.sheetParent;
    if (!parent || parent.attachedSheet != sheet || sender.window != sheet || self.clicked != 0)
        return;
    self.clicked = sender.tag;
    [parent endSheet:sheet returnCode:self.clicked > 0 ? NSModalResponseOK : NSModalResponseCancel];
}
@end
#endif

namespace hypha::app_compare::mac
{
using PrivatePickerPeer = std::function<bool(std::uint64_t, int)>;
using PrivatePickerResult = std::function<void(PickerChosenSource)>;

inline bool presentProductPickerSheet(NSWindow* owner, std::uint64_t epoch,
                                      int helperPid, int parentPid, bool explicitChoose,
                                      PrivatePickerPeer peerCurrent,
                                      PrivatePickerResult returned)
{
    if (! [NSThread isMainThread] || owner == nil || owner.attachedSheet != nil
        || ! explicitChoose || ! peerCurrent || ! returned
        || helperPid != ::getpid() || parentPid <= 1 || parentPid != ::getppid()
        || ! peerCurrent(epoch, parentPid))
        return false;

    auto rows = std::make_shared<ProductPickerRows>();
    if (! rows->open(epoch, helperPid, parentPid, NSWorkspace.sharedWorkspace.runningApplications,
                     explicitChoose, true))
        return false;
    constexpr CGFloat width = 396, rowHeight = 42, inset = 16;
    const CGFloat all = rowHeight * rows->size();
    const CGFloat visible = std::min(all, rowHeight * 7);
    auto* panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, width, visible + 98)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    if (!panel) return false;
    panel.releasedWhenClosed = NO;
    auto* target = [KirinHyphaPickerAction new];
    target.panel = panel;
    auto* heading = [NSTextField labelWithString:NSLocalizedString(@"Choose an app", nil)];
    heading.frame = NSMakeRect(inset, visible + 59, width - 2 * inset, 24);
    heading.font = [NSFont boldSystemFontOfSize:16];
    [panel.contentView addSubview:heading];
    auto* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(inset, 51, width - 2 * inset, visible)];
    scroll.hasVerticalScroller = all > visible;
    scroll.drawsBackground = NO;
    [panel.contentView addSubview:scroll];
    auto* list = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, scroll.contentSize.width, all)];
    scroll.documentView = list;
    for (std::size_t i = 0; i < rows->size(); ++i)
    {
        auto* button = [NSButton buttonWithTitle:rows->label(i) target:target action:@selector(choose:)];
        button.frame = NSMakeRect(0, all - (i + 1) * rowHeight + 2, list.bounds.size.width, rowHeight - 4);
        button.tag = static_cast<NSInteger>(i + 1); // index into this sheet; labels never bind a process
        button.bezelStyle = NSBezelStyleRegularSquare;
        button.alignment = NSTextAlignmentLeft;
        button.image = rows->icon(i);
        button.imagePosition = NSImageLeading;
        button.imageScaling = NSImageScaleProportionallyDown;
        button.lineBreakMode = NSLineBreakByTruncatingMiddle;
        button.toolTip = button.title;
        button.keyEquivalent = @"";
        [list addSubview:button];
    }
    [list scrollPoint:NSMakePoint(0, all - visible)];
    auto* cancel = [NSButton buttonWithTitle:NSLocalizedString(@"Cancel", nil) target:target action:@selector(choose:)];
    cancel.frame = NSMakeRect(width - inset - 112, 10, 112, 32);
    cancel.tag = -1;
    cancel.keyEquivalent = @"\033";
    [panel.contentView addSubview:cancel];
    panel.initialFirstResponder = cancel;
    panel.defaultButtonCell = nil;

    [owner beginSheet:panel completionHandler:^(NSModalResponse response) {
        const NSInteger tag = target.clicked;
        target.panel = nil;
        if (response == NSModalResponseOK && tag > 0 && static_cast<std::size_t>(tag) <= rows->size()
            && ::getppid() == parentPid && peerCurrent(epoch, parentPid))
        {
            auto token = rows->confirm(epoch, static_cast<std::size_t>(tag - 1), true, true);
            rows->retire();
            returned(std::move(token));
        }
        else
        {
            rows->retire();
            returned({});
        }
    }];
    return true;
}
}

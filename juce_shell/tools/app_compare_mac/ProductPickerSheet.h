#pragma once

#include "ProductPickerRows.h"
#import <objc/runtime.h>
#import <QuartzCore/QuartzCore.h>
#include <functional>
#include <memory>
#include <utility>

@interface KirinHyphaPickerAction : NSObject
@property(nonatomic, weak) NSWindow* panel;
@property(nonatomic, copy) void (^finish)(NSInteger);
- (void)choose:(NSButton*)sender;
@end

#if !defined(HYPHA_APP_NATIVE_ADMISSION_TARGET)
@implementation KirinHyphaPickerAction
- (void)choose:(NSButton*)sender
{
    auto done = self.finish;
    if (!done || !self.panel || sender.window != self.panel || sender.tag == 0)
        return;
    self.finish = nil;
    done(sender.tag);
}
@end
#endif

namespace hypha::app_compare::mac
{
using PrivatePickerPeer = std::function<bool(std::uint64_t, int)>;
using PrivatePickerResult = std::function<void(PickerChosenSource)>;

struct ProductPickerDisplayRow { NSString* name; NSImage* icon; bool playing; };

inline NSColor* pickerColor(unsigned rgb)
{
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 255) / 255.0
                              green:((rgb >> 8) & 255) / 255.0
                               blue:(rgb & 255) / 255.0 alpha:1];
}

// Shared drawing only: fixture display rows can never enter confirm or IPC.
inline NSView* productPickerContent(const std::vector<ProductPickerDisplayRow>& rows,
                                    KirinHyphaPickerAction* target, NSButton** cancelOut)
{
    constexpr CGFloat width = 396, rowHeight = 42, inset = 16;
    const CGFloat all = rowHeight * rows.size();
    const CGFloat visible = rows.empty() ? rowHeight : std::min(all, rowHeight * 7);
    auto* view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width, visible + 113)];
    view.wantsLayer = YES;
    view.layer.backgroundColor = pickerColor(0x16110D).CGColor;
    view.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    auto* heading = [NSTextField labelWithString:NSLocalizedString(@"Choose an app", nil)];
    heading.frame = NSMakeRect(inset, visible + 62, width - 2 * inset, 24);
    heading.font = [NSFont boldSystemFontOfSize:18];
    heading.textColor = pickerColor(0xE8E2D8);
    [view addSubview:heading];

    if (rows.empty())
    {
        auto* empty = [NSTextField labelWithString:NSLocalizedString(@"No apps available", nil)];
        empty.textColor = pickerColor(0xE8E2D8);
        empty.frame = NSMakeRect(inset, 56, width - 2 * inset, 22);
        [view addSubview:empty];
    }
    else
    {
        auto* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(inset, 51, width - 2 * inset, visible)];
        scroll.hasVerticalScroller = all > visible;
        scroll.drawsBackground = NO;
        [view addSubview:scroll];
        auto* list = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, scroll.contentSize.width, all)];
        scroll.documentView = list;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const auto& row = rows[i];
            auto* button = [NSButton buttonWithTitle:row.name target:target action:@selector(choose:)];
            button.frame = NSMakeRect(0, all - (i + 1) * rowHeight + 2, list.bounds.size.width, rowHeight - 4);
            button.tag = static_cast<NSInteger>(i + 1);
            button.bezelStyle = NSBezelStyleRegularSquare;
            button.alignment = NSTextAlignmentLeft;
            button.image = row.icon;
            button.imagePosition = row.icon ? NSImageLeading : NSNoImage;
            button.imageScaling = NSImageScaleProportionallyDown;
            button.toolTip = row.name;
            [button setAccessibilityLabel:row.name];
            const auto style = @{NSForegroundColorAttributeName: pickerColor(0xE8E2D8),
                                 NSFontAttributeName: [NSFont systemFontOfSize:15 weight:NSFontWeightMedium]};
            auto* title = [[NSMutableAttributedString alloc] initWithString:row.name attributes:style];
            if (row.playing)
                [title appendAttributedString:[[NSAttributedString alloc]
                    initWithString:[@"  ·  " stringByAppendingString:NSLocalizedString(@"Playing", nil)]
                    attributes:@{NSForegroundColorAttributeName: pickerColor(0xC9A15A),
                                 NSFontAttributeName: [NSFont systemFontOfSize:11]}]];
            button.attributedTitle = title;
            button.lineBreakMode = NSLineBreakByTruncatingMiddle;
            [list addSubview:button];
        }
        [list scrollPoint:NSMakePoint(0, all - visible)];
    }
    auto* cancel = [NSButton buttonWithTitle:NSLocalizedString(@"Cancel", nil) target:target action:@selector(choose:)];
    cancel.frame = NSMakeRect(width - inset - 112, 10, 112, 32);
    cancel.tag = -1;
    cancel.keyEquivalent = @"\x1b";
    [view addSubview:cancel];
    if (cancelOut) *cancelOut = cancel;
    return view;
}

inline char pickerAssociationKey;
inline void retireProductPicker(NSWindow* owner)
{
    KirinHyphaPickerAction* target = objc_getAssociatedObject(owner, &pickerAssociationKey);
    target.finish = nil;
    target.panel = nil;
    objc_setAssociatedObject(owner, &pickerAssociationKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

inline bool presentProductPickerSheet(NSWindow* owner, std::uint64_t epoch,
                                      int helperPid, int parentPid, bool explicitChoose,
                                      PrivatePickerPeer peerCurrent,
                                      PrivatePickerResult returned)
{
    if (![NSThread isMainThread] || !owner || objc_getAssociatedObject(owner, &pickerAssociationKey)
        || !explicitChoose || !peerCurrent || !returned || helperPid != ::getpid()
        || parentPid <= 1 || parentPid != ::getppid() || !peerCurrent(epoch, parentPid))
        return false;

    auto rows = std::make_shared<ProductPickerRows>();
    if (rows->open(epoch, helperPid, parentPid, NSWorkspace.sharedWorkspace.runningApplications,
                   explicitChoose, true) == ProductPickerRows::OpenResult::rejected)
        return false;

    auto* target = [KirinHyphaPickerAction new];
    target.panel = owner;
    target.finish = ^(NSInteger tag) {
        auto token = tag > 0 && static_cast<std::size_t>(tag) <= rows->size()
            && ::getppid() == parentPid && peerCurrent(epoch, parentPid)
            ? rows->confirm(epoch, static_cast<std::size_t>(tag - 1), true, true)
            : PickerChosenSource {};
        rows->retire();
        returned(std::move(token));
    };
    // NSButton target is weak. The window owns the target; the target only
    // weakly refers back. No action closes the window ahead of chooser.poll().
    objc_setAssociatedObject(owner, &pickerAssociationKey, target, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    std::vector<ProductPickerDisplayRow> data;
    for (std::size_t i = 0; i < rows->size(); ++i)
        data.push_back({rows->label(i), rows->icon(i), rows->outputActive(i)});
    NSButton* cancel = nil;
    auto* view = productPickerContent(data, target, &cancel);
    owner.contentView = view;
    [owner setContentSize:view.frame.size];
    owner.backgroundColor = pickerColor(0x16110D);
    owner.initialFirstResponder = cancel;
    owner.defaultButtonCell = nil;
    return true;
}
}

#pragma once

#include "ProductPickerRows.h"
#import <objc/runtime.h>
#import <QuartzCore/QuartzCore.h>
#include <functional>
#include <cmath>
#include <memory>
#include <utility>

@interface KirinHyphaPickerAction : NSObject
@property(nonatomic, weak) NSWindow* panel;
@property(nonatomic, copy) void (^finish)(NSInteger);
- (void)choose:(NSButton*)sender;
@end

// Keep NSButton's keyboard and accessibility behavior; draw only its visual
// treatment. The tracking area carries no chooser state and grants nothing.
@interface KirinHyphaPickerButton : NSButton
@property(nonatomic, strong) NSTrackingArea* hoverTracking;
@property(nonatomic) BOOL pointerInside;
@property(nonatomic, strong) NSImage* rowIcon;
@property(nonatomic, copy) NSAttributedString* rowCaption;
@end

#if !defined(HYPHA_APP_NATIVE_ADMISSION_TARGET)
@implementation KirinHyphaPickerButton
- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    if (self.hoverTracking) [self removeTrackingArea:self.hoverTracking];
    self.hoverTracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:(NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect)
        owner:self userInfo:nil];
    [self addTrackingArea:self.hoverTracking];
}
- (void)mouseEntered:(NSEvent*)event { (void)event; self.pointerInside = YES; [self setNeedsDisplay:YES]; }
- (void)mouseExited:(NSEvent*)event { (void)event; self.pointerInside = NO; [self setNeedsDisplay:YES]; }
- (BOOL)becomeFirstResponder
{
    const BOOL accepted = [super becomeFirstResponder]; [self setNeedsDisplay:YES]; return accepted;
}
- (BOOL)resignFirstResponder
{
    const BOOL accepted = [super resignFirstResponder]; [self setNeedsDisplay:YES]; return accepted;
}
- (void)drawRect:(NSRect)dirty
{
    if (self.rowCaption)
    {
        constexpr CGFloat iconSize = 30, textOffset = 42;
        [self.rowIcon drawInRect:NSMakeRect(0, (NSHeight(self.bounds) - iconSize) / 2, iconSize, iconSize)
                        fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
                         fraction:1 respectFlipped:YES hints:nil];
        const CGFloat height = std::ceil(self.rowCaption.size.height);
        const CGFloat width = std::max<CGFloat>(0, NSWidth(self.bounds) - textOffset - 8);
        [self.rowCaption drawWithRect:NSMakeRect(textOffset, (NSHeight(self.bounds) - height) / 2, width, height)
                             options:(NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingTruncatesLastVisibleLine)];
    }
    else [super drawRect:dirty];
    if (self.pointerInside || self.window.firstResponder == self)
    {
        [[NSColor colorWithSRGBRed:0.79 green:0.63 blue:0.35 alpha:1] setStroke];
        auto* outline = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 0.75, 0.75)
                                                       xRadius:5 yRadius:5];
        outline.lineWidth = 1;
        [outline stroke];
    }
}
@end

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
    constexpr CGFloat width = 396, rowHeight = 42, inset = 16, left = 20, bottom = 20;
    const CGFloat all = rowHeight * rows.size();
    const CGFloat visible = rows.empty() ? rowHeight : std::min(all, rowHeight * 7);
    auto* view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width, visible + bottom + 62)];
    view.wantsLayer = YES;
    view.layer.backgroundColor = pickerColor(0x16110D).CGColor;
    view.layer.borderWidth = 1;
    view.layer.borderColor = pickerColor(0x695234).CGColor;
    view.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    auto* heading = [NSTextField labelWithString:NSLocalizedString(@"Choose an app", nil)];
    heading.frame = NSMakeRect(left, visible + bottom + 12, width - 2 * inset - 44, 25);
    heading.font = [NSFont systemFontOfSize:20 weight:NSFontWeightSemibold];
    heading.textColor = pickerColor(0xE8E2D8);
    [view addSubview:heading];
    auto* line = [[NSView alloc] initWithFrame:NSMakeRect(left, visible + bottom + 3, width - 2 * inset - 8, 1)];
    line.wantsLayer = YES;
    line.layer.backgroundColor = pickerColor(0x695234).CGColor;
    [view addSubview:line];

    if (rows.empty())
    {
        auto* empty = [NSTextField labelWithString:NSLocalizedString(@"No apps available", nil)];
        empty.textColor = pickerColor(0xE8E2D8);
        empty.frame = NSMakeRect(left, bottom + 10, width - 2 * left, 22);
        [view addSubview:empty];
    }
    else
    {
        auto* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(left, bottom, width - left - inset, visible)];
        scroll.hasVerticalScroller = all > visible;
        scroll.drawsBackground = NO;
        [view addSubview:scroll];
        auto* list = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, scroll.contentSize.width, all)];
        scroll.documentView = list;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const auto& row = rows[i];
            auto* button = [[KirinHyphaPickerButton alloc] initWithFrame:NSZeroRect];
            button.title = row.name;
            button.target = target;
            button.action = @selector(choose:);
            button.frame = NSMakeRect(0, all - (i + 1) * rowHeight + 2, list.bounds.size.width, rowHeight - 4);
            button.tag = static_cast<NSInteger>(i + 1);
            button.bordered = NO;
            button.focusRingType = NSFocusRingTypeNone;
            [button setButtonType:NSButtonTypeMomentaryChange];
            button.alignment = NSTextAlignmentLeft;
            NSImage* icon = [row.icon copy];
            icon.size = NSMakeSize(30, 30);
            button.rowIcon = icon;
            button.toolTip = row.name;
            [button setAccessibilityLabel:row.name];
            const auto style = @{NSForegroundColorAttributeName: pickerColor(0xE8E2D8),
                                 NSFontAttributeName: [NSFont systemFontOfSize:15 weight:NSFontWeightMedium]};
            auto* title = [[NSMutableAttributedString alloc] initWithString:row.name attributes:style];
            if (row.playing)
                [title appendAttributedString:[[NSAttributedString alloc]
                    initWithString:[@"  \u00B7  " stringByAppendingString:NSLocalizedString(@"Playing", nil)]
                    attributes:@{NSForegroundColorAttributeName: pickerColor(0xC9A15A),
                                 NSFontAttributeName: [NSFont systemFontOfSize:11]}]];
            auto* paragraph = [[NSMutableParagraphStyle alloc] init];
            paragraph.lineBreakMode = NSLineBreakByTruncatingTail;
            [title addAttribute:NSParagraphStyleAttributeName value:paragraph range:NSMakeRange(0, title.length)];
            button.rowCaption = title;
            button.lineBreakMode = NSLineBreakByTruncatingMiddle;
            [list addSubview:button];
        }
        [list scrollPoint:NSMakePoint(0, all - visible)];
    }
    auto* cancel = [[KirinHyphaPickerButton alloc] initWithFrame:NSMakeRect(width - inset - 30, visible + bottom + 9, 30, 30)];
    cancel.bordered = NO;
    cancel.focusRingType = NSFocusRingTypeNone;
    [cancel setButtonType:NSButtonTypeMomentaryChange];
    cancel.attributedTitle = [[NSAttributedString alloc] initWithString:@"\u00D7"
        attributes:@{NSForegroundColorAttributeName: pickerColor(0xC9A15A),
                     NSFontAttributeName: [NSFont systemFontOfSize:20 weight:NSFontWeightMedium]}];
    cancel.target = target;
    cancel.action = @selector(choose:);
    cancel.tag = -1;
    cancel.keyEquivalent = @"\x1b";
    [cancel setAccessibilityLabel:NSLocalizedString(@"Cancel", nil)];
    cancel.toolTip = NSLocalizedString(@"Cancel", nil);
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
    // AppKit sizes an attached content view to the existing window. Save
    // the desired size before that handoff; the provisional 420x125 window
    // must never become the source of truth for the picker layout.
    const auto desiredContentSize = view.frame.size;
    [owner setContentSize:desiredContentSize];
    owner.contentView = view;
    owner.backgroundColor = pickerColor(0x16110D);
    owner.hasShadow = YES;
    owner.initialFirstResponder = cancel;
    owner.defaultButtonCell = nil;
    return true;
}
}

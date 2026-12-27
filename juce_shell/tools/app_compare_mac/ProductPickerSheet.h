#pragma once

#include "ProductPickerRows.h"
#import <objc/runtime.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <functional>
#include <cmath>
#include <memory>
#include <utility>

@interface KirinHyphaPickerAction : NSObject
@property(nonatomic, weak) NSWindow* panel;
@property(nonatomic, copy) void (^finish)(NSInteger);
@property(nonatomic, copy) NSArray<NSButton*>* keys;
@property(nonatomic, weak) NSButton* initialRow;
@property(nonatomic) BOOL keyboardOutline;
- (NSButton*)outlinedButton;
- (void)refreshOutline:(NSNotification*)note;
- (BOOL)dispatchKey:(NSEvent*)event sender:(NSButton*)sender;
- (void)choose:(NSButton*)sender;
@end

// Keep NSButton's keyboard and accessibility behavior; draw only its visual
// treatment. The tracking area carries no chooser state and grants nothing.
@interface KirinHyphaPickerButton : NSButton
@property(nonatomic, strong) NSTrackingArea* hoverTracking;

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
        options:(NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect)
        owner:self userInfo:nil];
    [self addTrackingArea:self.hoverTracking];
}
- (void)pointerChanged
{
    auto* target = (KirinHyphaPickerAction*)self.target;
    if ([target isKindOfClass:KirinHyphaPickerAction.class])
    { target.keyboardOutline = NO; [target refreshOutline:nil]; }
}
- (void)mouseEntered:(NSEvent*)event { (void)event; [self pointerChanged]; }
- (void)mouseMoved:(NSEvent*)event { (void)event; [self pointerChanged]; }
- (void)mouseExited:(NSEvent*)event { (void)event; [self pointerChanged]; }
- (BOOL)acceptsFirstResponder { return YES; }
// AXPress takes the same one-shot target as a click; some macOS versions run it but report NO.
- (BOOL)accessibilityPerformPress
{
    if (!self.enabled) return NO;
    [self performClick:nil];
    return YES;
}
- (void)keyDown:(NSEvent*)event
{
    auto* target = (KirinHyphaPickerAction*)self.target;
    if (![target isKindOfClass:KirinHyphaPickerAction.class] || ![target dispatchKey:event sender:self])
        [super keyDown:event];
}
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
    auto* target = (KirinHyphaPickerAction*)self.target;
    if ([target isKindOfClass:KirinHyphaPickerAction.class] && [target outlinedButton] == self)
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
- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }
- (NSButton*)outlinedButton
{
    if (!self.panel || !self.panel.isKeyWindow) return nil;
    auto* focused = [self.keys containsObject:self.panel.firstResponder] ? (NSButton*)self.panel.firstResponder : nil;
    if (self.keyboardOutline && focused && focused.enabled) return focused;
    const NSPoint mouse = self.panel.mouseLocationOutsideOfEventStream;
    for (NSButton* button in self.keys)
    {
        if (!button.enabled || button.hidden || button.window != self.panel) continue;
        const NSPoint position = [button convertPoint:mouse fromView:nil];
        if (NSPointInRect(position, button.visibleRect)) return button;
    }
    return focused && focused.enabled ? focused : nil;
}
- (void)refreshOutline:(NSNotification*)note
{
    (void)note;
    for (NSButton* button in self.keys) [button setNeedsDisplay:YES];
}
- (BOOL)dispatchKey:(NSEvent*)event sender:(NSButton*)sender
{
    // This acts only in the currently visible picker, through the exact same
    // one-shot target as a click or VoiceOver AXPress.
    if (!self.finish || !self.panel || sender.window != self.panel || !sender.enabled) return NO;
    const auto where = [self.keys indexOfObjectIdenticalTo:sender];
    const auto key = event.charactersIgnoringModifiers;
    if (where == NSNotFound || key.length != 1) return NO;
    if ((event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagOption
                                | NSEventModifierFlagControl)) != 0) return NO;
    const unichar ch = [key characterAtIndex:0];
    if (ch == 0x1b)
    {
        [self.keys.lastObject performClick:nil];  // cancel is always last
        return YES;
    }
    if (ch == '\r' || ch == '\n' || ch == NSEnterCharacter)
    {
        [sender performClick:nil];
        return YES;
    }
    const auto count = static_cast<NSInteger>(self.keys.count);
    const auto ix = static_cast<NSInteger>(where);
    NSInteger next = ix;
    if (ch == '\t' || ch == NSBackTabCharacter)
    {
        const bool back = ch == NSBackTabCharacter || (event.modifierFlags & NSEventModifierFlagShift) != 0;
        next = (ix + (back ? count - 1 : 1)) % count;
    }
    else if (ch == NSUpArrowFunctionKey || ch == NSDownArrowFunctionKey)
        next = ix == count - 1 ? (ch == NSUpArrowFunctionKey ? std::max<NSInteger>(0, count - 2) : 0)
                              : std::clamp<NSInteger>(ix + (ch == NSUpArrowFunctionKey ? -1 : 1), 0,
                                                      std::max<NSInteger>(0, count - 2));
    else return NO;
    auto* button = self.keys[static_cast<NSUInteger>(next)];
    self.keyboardOutline = YES;
    if ([self.panel makeFirstResponder:button]) [button scrollRectToVisible:button.bounds];
    [self refreshOutline:nil];
    return YES;
}
- (void)choose:(NSButton*)sender
{
    auto done = self.finish;
    if (!done || !self.panel || sender.window != self.panel || ![self.keys containsObject:sender] || sender.tag == 0)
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
                                    KirinHyphaPickerAction* target, NSButton** cancelOut, bool listingUnavailable = false,
                                    NSString* refreshNotice = nil)
{
    constexpr CGFloat width = 396, rowHeight = 42, inset = 16, left = 20, bottom = 20;
    const CGFloat all = rowHeight * rows.size();
    const CGFloat visible = rows.empty() ? rowHeight : std::min(all, rowHeight * 7);
    const CGFloat overflowFootnote = all > visible ? 18 : 0;
    const CGFloat sourceNotice = 26;
    const CGFloat refreshNoticeHeight = !rows.empty() && refreshNotice.length != 0 ? 24 : 0;
    auto* view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width, visible + bottom + 62 + overflowFootnote + sourceNotice + refreshNoticeHeight)];
    view.wantsLayer = YES;
    view.layer.backgroundColor = pickerColor(0x16110D).CGColor;
    view.layer.borderWidth = 1;
    view.layer.borderColor = pickerColor(0x695234).CGColor;
    view.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    auto* heading = [NSTextField labelWithString:NSLocalizedString(@"Choose an app", nil)];
    constexpr CGFloat headingInset = inset + 36; // reserve equal space on both sides of the heading
    heading.frame = NSMakeRect(headingInset, visible + bottom + overflowFootnote + sourceNotice + refreshNoticeHeight + 12, width - 2 * headingInset, 25);
    heading.alignment = NSTextAlignmentCenter;
    heading.font = [NSFont systemFontOfSize:20 weight:NSFontWeightSemibold];
    heading.textColor = pickerColor(0xE8E2D8);
    [view addSubview:heading];
    auto* sourceHint = [NSTextField labelWithString:NSLocalizedString(@"Protected or external audio may be unavailable.", nil)];
    sourceHint.frame = NSMakeRect(left, visible + bottom + overflowFootnote + refreshNoticeHeight + 7, width - 2 * left, sourceNotice);
    sourceHint.alignment = NSTextAlignmentCenter;
    sourceHint.font = [NSFont systemFontOfSize:11];
    sourceHint.textColor = pickerColor(0xD0C7B9);
    [view addSubview:sourceHint];

    auto* line = [[NSView alloc] initWithFrame:NSMakeRect(left, visible + bottom + overflowFootnote + refreshNoticeHeight + 3, width - 2 * inset - 8, 1)];
    line.wantsLayer = YES;
    line.layer.backgroundColor = pickerColor(0x695234).CGColor;
    [view addSubview:line];
    if (refreshNoticeHeight > 0)
    {
        auto* notice = [NSTextField labelWithString:refreshNotice];
        notice.frame = NSMakeRect(left, visible + bottom + overflowFootnote + 2, width - 2 * left, refreshNoticeHeight);
        notice.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
        notice.alignment = NSTextAlignmentCenter;
        notice.textColor = pickerColor(0xE8E2D8);
        [view addSubview:notice];
    }

    auto* keys = [NSMutableArray<NSButton*> array];
    NSButton* firstPlaying = nil;
    if (rows.empty())
    {
        auto* empty = [NSTextField labelWithString:listingUnavailable
            ? NSLocalizedString(@"Could not list apps. Reopen the picker.", nil) : NSLocalizedString(@"No apps available", nil)];
        empty.textColor = pickerColor(0xE8E2D8);
        empty.frame = NSMakeRect(left, bottom + 10, width - 2 * left, 22);
        [view addSubview:empty];
    }
    else
    {
        auto* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(left, bottom + overflowFootnote, width - 2 * left, visible)];
        scroll.hasVerticalScroller = all > visible;
        scroll.drawsBackground = NO;
        [view addSubview:scroll];
        scroll.contentView.postsBoundsChangedNotifications = YES;
        [[NSNotificationCenter defaultCenter] addObserver:target selector:@selector(refreshOutline:)
            name:NSViewBoundsDidChangeNotification object:scroll.contentView];
        if (overflowFootnote > 0)
        {
            auto* hint = [NSTextField labelWithString:NSLocalizedString(@"Scroll to see more apps", nil)];
            hint.frame = NSMakeRect(left, bottom, width - 2 * left, overflowFootnote);
            hint.textColor = pickerColor(0xC9A15A);
            hint.font = [NSFont systemFontOfSize:11];
            [view addSubview:hint];
        }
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
            auto* accessible = row.playing
                ? [NSString stringWithFormat:@"%@, %@", row.name, NSLocalizedString(@"Audio output active", nil)] : row.name;
            [button setAccessibilityRole:NSAccessibilityButtonRole]; // a borderless momentary-change NSButton reports AXUnknown
            [button setAccessibilityLabel:accessible];
            [keys addObject:button];
            if (!firstPlaying && row.playing) firstPlaying = button;
            const auto style = @{NSForegroundColorAttributeName: pickerColor(0xE8E2D8),
                                 NSFontAttributeName: [NSFont systemFontOfSize:15 weight:NSFontWeightMedium]};
            auto* title = [[NSMutableAttributedString alloc] initWithString:row.name attributes:style];
            if (row.playing)
                [title appendAttributedString:[[NSAttributedString alloc]
                    initWithString:[@"  \u00B7  " stringByAppendingString:NSLocalizedString(@"Audio output active", nil)]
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
    auto* cancel = [[KirinHyphaPickerButton alloc] initWithFrame:NSMakeRect(width - inset - 30, visible + bottom + overflowFootnote + sourceNotice + refreshNoticeHeight + 9, 30, 30)];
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
    [cancel setAccessibilityRole:NSAccessibilityButtonRole];
    [cancel setAccessibilityLabel:NSLocalizedString(@"Cancel", nil)];
    cancel.toolTip = NSLocalizedString(@"Cancel", nil);
    [view addSubview:cancel];
    [keys addObject:cancel];
    target.keys = keys;
    target.initialRow = firstPlaying ? firstPlaying : keys.firstObject;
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
                                      PrivatePickerResult returned,
                                      NSString* refreshNotice = nil)
{
    if (![NSThread isMainThread] || !owner || objc_getAssociatedObject(owner, &pickerAssociationKey)
        || !explicitChoose || !peerCurrent || !returned || helperPid != ::getpid()
        || parentPid <= 1 || parentPid != ::getppid() || !peerCurrent(epoch, parentPid))
        return false;

    auto rows = std::make_shared<ProductPickerRows>();
    const auto listing = rows->open(epoch, helperPid, parentPid, NSWorkspace.sharedWorkspace.runningApplications,
                                    explicitChoose, true);
    if (listing == ProductPickerRows::OpenResult::rejected)
        return false;

    auto* target = [KirinHyphaPickerAction new];
    target.panel = owner;
    [[NSNotificationCenter defaultCenter] addObserver:target selector:@selector(refreshOutline:)
        name:NSWindowDidResignKeyNotification object:owner];
    [[NSNotificationCenter defaultCenter] addObserver:target selector:@selector(refreshOutline:)
        name:NSWindowDidBecomeKeyNotification object:owner];
    __weak NSWindow* weakOwner = owner;
    target.finish = ^(NSInteger tag) {
        auto failure = ProductPickerRows::ConfirmFailure::none;
        auto token = tag > 0 && static_cast<std::size_t>(tag) <= rows->size()
            && ::getppid() == parentPid && peerCurrent(epoch, parentPid)
            ? rows->confirm(epoch, static_cast<std::size_t>(tag - 1), true, true, &failure)
            : PickerChosenSource {};
        rows->retire();
        // Only a failed explicit row click can replace the snapshot; idle
        // enumeration and selection focus never move a row or grant a source.
        if (failure != ProductPickerRows::ConfirmFailure::none)
        {
            auto* currentOwner = weakOwner;
            if (currentOwner && ::getppid() == parentPid && peerCurrent(epoch, parentPid))
            {
                auto* notice = failure == ProductPickerRows::ConfirmFailure::departed
                    ? NSLocalizedString(@"That app has quit. Choose another app.", nil)
                    : NSLocalizedString(@"Could not list apps. Reopen the picker.", nil);
                retireProductPicker(currentOwner);
                if (presentProductPickerSheet(currentOwner, epoch, helperPid, parentPid,
                    explicitChoose, peerCurrent, returned, notice)) return;
            }
        }
        returned(std::move(token));
    };
    // NSButton target is weak. The window owns the target; the target only
    // weakly refers back. No action closes the window ahead of chooser.poll().
    objc_setAssociatedObject(owner, &pickerAssociationKey, target, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    std::vector<ProductPickerDisplayRow> data;
    for (std::size_t i = 0; i < rows->size(); ++i)
        data.push_back({rows->label(i), rows->icon(i), rows->outputActive(i)});
    NSButton* cancel = nil;
    auto* view = productPickerContent(data, target, &cancel, listing == ProductPickerRows::OpenResult::listingUnavailable, refreshNotice);
    // AppKit sizes an attached content view to the existing window. Save
    // the desired size before that handoff; the provisional 420x125 window
    // must never become the source of truth for the picker layout.
    const auto desiredContentSize = view.frame.size;
    [owner setContentSize:desiredContentSize];
    owner.contentView = view;
    owner.backgroundColor = pickerColor(0x16110D);
    owner.hasShadow = YES;
    owner.title = NSLocalizedString(@"Choose an app", nil);
    owner.initialFirstResponder = target.initialRow ? target.initialRow : cancel;
    if (refreshNotice) [owner makeFirstResponder:owner.initialFirstResponder];
    owner.defaultButtonCell = nil;
    return true;
}
}

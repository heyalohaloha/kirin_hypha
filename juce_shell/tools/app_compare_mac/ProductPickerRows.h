#pragma once

#include "ProductPickerAppKit.h"
#include "PickerLanguage.h"
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
#include "SelectedProcessFamilyNative.h"
#endif
#import <CoreAudio/CoreAudio.h>
#import <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <vector>

namespace hypha::app_compare::mac
{
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
using ListAudio = native_family::RunningOutput;
#else
struct ListAudio // an SDK without process objects cannot say who is playing
{
    void read() {}
    bool playing(ProcessIdentity, int) { return false; }
};
#endif
// AppKit main-thread model. The UI must hold this model only while showing
// the matching authenticated offer. No source is preselected, persisted, or
// inferred from a window title. A selection has not obtained audio permission.
class ProductPickerRows final
{
public:
    struct DisplayRow
    {
        NSRunningApplication* app = nil;
        NSString* displayName = nil;
        ProcessIdentity shown {};
        // Running output (of the app or its helpers) is a sort hint, NOT evidence of audible samples,
        // a permitted tap, or a muted source. A silent or unknown app stays selectable.
        bool outputActive = false;
    };

    ProductPickerRows() = default;
    ProductPickerRows(const ProductPickerRows&) = delete;
    ProductPickerRows& operator=(const ProductPickerRows&) = delete;

    enum class OpenResult { rejected, empty, populated, listingUnavailable };

    OpenResult open(std::uint64_t epoch, int helper, int host,
              NSArray<NSRunningApplication*>* regularApps,
              bool explicitChoose, bool currentAuthenticatedPeer)
    {
        if (! [NSThread isMainThread] || ! explicitChoose || ! currentAuthenticatedPeer
            || epoch <= lastEpoch || helper <= 1 || host <= 1 || helper == host)
            return OpenResult::rejected;
        retire();
        lastEpoch = epoch;
        helperPid = helper;
        hostPid = host;
        NSIndexSet* owners = windowOwners();
        if (owners == nil || regularApps == nil) return OpenResult::listingUnavailable;
        NSString* hostBundle = [NSRunningApplication runningApplicationWithProcessIdentifier:host].bundleIdentifier.lowercaseString;
        // Read the audio processes once for the whole list.
        ListAudio audio;
        if (@available(macOS 14.2, *)) audio.read();
        for (NSRunningApplication* app in regularApps)
        {
            const auto pid = app.processIdentifier;
            if (pid <= 1 || ! [owners containsIndex:static_cast<NSUInteger>(pid)] || excluded(app, hostBundle))
                continue;
            const auto shown = readRegularPickerApplication(app, helperPid, hostPid);
            auto* name = cleanedName(app.localizedName);
            if (name.length == 0) name = cleanedName(app.bundleURL.lastPathComponent.stringByDeletingPathExtension);
            if (name.length == 0) name = cleanedName(app.executableURL.lastPathComponent);
            if (name.length == 0) name = [NSString stringWithFormat:NSLocalizedString(@"Unnamed app (%d)",nil), pid];
            if (shown.pid > 1 && name.length != 0)
                rows.push_back({app, name, shown, audio.playing(shown, host)});
        }
        if (rows.empty())
            return OpenResult::empty; // valid offer, but never open a selection token
        std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
            if (a.outputActive != b.outputActive) return a.outputActive;
            const auto order = [a.displayName localizedStandardCompare:b.displayName];
            if (order != NSOrderedSame) return order == NSOrderedAscending;
            if (a.shown.pid != b.shown.pid) return a.shown.pid < b.shown.pid;
            if (a.shown.birthSeconds != b.shown.birthSeconds) return a.shown.birthSeconds < b.shown.birthSeconds;
            return a.shown.birthMicroseconds < b.shown.birthMicroseconds;
        });
        selection.open(epoch);
        return OpenResult::populated;
    }

    std::size_t size() const noexcept { return [NSThread isMainThread] ? rows.size() : 0; }
    NSString* label(std::size_t row) const noexcept
    {
        if (! [NSThread isMainThread] || row >= rows.size()) return nil;
        const auto& choice = rows[row];
        for (const auto& other : rows)
            if (other.shown.pid != choice.shown.pid && [other.displayName localizedStandardCompare:choice.displayName] == NSOrderedSame)
                return [NSString stringWithFormat:@"(%d) %@", choice.shown.pid, choice.displayName];
        return choice.displayName;
    }
    bool outputActive(std::size_t row) const noexcept
    {
        return [NSThread isMainThread] && row < rows.size() && rows[row].outputActive;
    }

    NSImage* icon(std::size_t row) const
    {
        if (! [NSThread isMainThread] || row >= rows.size()) return nil;
        NSImage* image = [rows[row].app.icon copy];
        image.size = NSMakeSize(26, 26);
        return image;
    }

    // UI should call this only from its explicit confirmation action, not
    // when inserting items, focusing the first row, or processing IPC.
    enum class ConfirmFailure { none, departed, unavailable };
    PickerChosenSource confirm(std::uint64_t epoch, std::size_t row,
                            bool explicitUserConfirmation, bool currentAuthenticatedPeer,
                            ConfirmFailure* failure = nullptr) noexcept
    {
        if (failure) *failure = ConfirmFailure::none;
        if (! [NSThread isMainThread] || epoch != lastEpoch)
            return {};
        if (! currentAuthenticatedPeer)
        {
            retire();
            return {};
        }
        if (! explicitUserConfirmation)
            return {};
        auto* owners = windowOwners();
        const auto chosen = row < rows.size()
            && [owners containsIndex:static_cast<NSUInteger>(rows[row].shown.pid)]
            ? consumeProductPickerRow(selection, epoch, rows[row].app, rows[row].shown, helperPid, hostPid)
            : ProcessIdentity {};
        if (failure && chosen.pid <= 1 && row < rows.size())
        {
            const auto& displayed = rows[row];
            const auto current = readRegularPickerApplication(displayed.app, helperPid, hostPid);
            const auto& shown = displayed.shown;
            // A departed or reused PID must never choose the replacement. An
            // unavailable window/list alone is not evidence of process exit.
            const bool replaced = current.pid == shown.pid && current.pid > 1
                && (current.birthSeconds != shown.birthSeconds || current.birthMicroseconds != shown.birthMicroseconds);
            *failure = displayed.app.terminated || replaced
                ? ConfirmFailure::departed : ConfirmFailure::unavailable;
        }
        std::array<char,192> display {};
        if (chosen.pid > 1)
        {
            NSUInteger used = 0; auto* name = label(row);
            [name getBytes:display.data() maxLength:display.size()-1 usedLength:&used
                 encoding:NSUTF8StringEncoding options:0 range:NSMakeRange(0,name.length) remainingRange:nullptr];
            display[used]=0;
        }
        const auto parent = hostPid;
        retire();
        if (chosen.pid <= 1)
            return {};
        return PickerChosenSource(chosen, epoch, parent, display);
    }

    void retire() noexcept
    {
        if (! [NSThread isMainThread])
            return;
        selection.cancel();
        rows.clear();
        helperPid = hostPid = 0;
    }

private:
    static NSString* cleanedName(NSString* name)
    {
        return [[[name componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet]
            componentsJoinedByString:@" "] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    }
    // Metadata only: never read a window title, copy a window image or request
    // recording access. Include normal windows on other Spaces and minimised ones.
    static NSIndexSet* windowOwners()
    {
        auto* result = [NSMutableIndexSet indexSet];
        const auto options = kCGWindowListOptionAll | kCGWindowListExcludeDesktopElements;
        NSArray* windows = CFBridgingRelease(CGWindowListCopyWindowInfo(options, kCGNullWindowID));
        if (windows == nil) return nil; // API failure is not a successful empty result
        for (NSDictionary* w in windows)
        {
            NSNumber* layer = w[(__bridge NSString*) kCGWindowLayer];
            NSNumber* pid = w[(__bridge NSString*) kCGWindowOwnerPID];
            if (layer && layer.intValue == 0 && pid.intValue > 1)
                [result addIndex:pid.unsignedIntegerValue];
        }
        return result;
    }

    static bool excluded(NSRunningApplication* app, NSString* host)
    {
        NSString* bundle = app.bundleIdentifier.lowercaseString;
        if ([bundle isEqualToString:host] || [bundle hasPrefix:@"com.kirinmastering.hypha"]
            || [app.bundleURL.path hasPrefix:@"/System/Library/"]
            || [bundle isEqualToString:@"com.apple.finder"] || [bundle isEqualToString:@"com.apple.dock"]
            || [bundle isEqualToString:@"com.apple.systemuiserver"] || [bundle isEqualToString:@"com.apple.systempreferences"])
            return true;
        // The direct parent can be a plug-in host proxy, not the DAW's GUI.
        // These exclusions are never used to identify or select an audio source.
        NSString* executable = app.executableURL.lastPathComponent.lowercaseString;
        if (executable.length == 0) return false;
        return [@[@"logic pro", @"logic pro x", @"reaper", @"pro tools", @"garageband",
                  @"ableton live", @"live", @"studio one", @"cubase", @"nuendo", @"bitwig studio",
                  @"fl studio", @"digital performer", @"reason"] containsObject:executable]
            || [bundle hasPrefix:@"com.ableton.live"] || [bundle hasPrefix:@"com.steinberg.cubase"]
            || [bundle hasPrefix:@"com.steinberg.nuendo"] || [bundle hasPrefix:@"com.presonus.studioone"];
    }

    std::vector<DisplayRow> rows;
    ProductPickerSelection selection;
    std::uint64_t lastEpoch = 0;
    int helperPid = 0, hostPid = 0;
};
}

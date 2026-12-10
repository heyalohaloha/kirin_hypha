#pragma once

#include "ProductPickerRows.h"
#include <functional>
#include <memory>
#include <utility>

namespace hypha::app_compare::mac
{
// Only the signed product control owner can supply the live authenticated
// session check and an existing window. No source is opened by the sheet;
// its sole output is the move-only token from a local affirmative click.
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
    auto* choices = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 320, 28)
                                             pullsDown:NO];
    if (! rows->populateNativeMenu(choices, epoch, helperPid, parentPid, true, true))
        return false;

    auto* sheet = [NSAlert new];
    sheet.messageText = NSLocalizedString(@"Choose an app", nil);
    sheet.accessoryView = choices;
    [sheet addButtonWithTitle:NSLocalizedString(@"Select", nil)];
    [sheet addButtonWithTitle:NSLocalizedString(@"Cancel", nil)];
    [sheet beginSheetModalForWindow:owner completionHandler:^(NSModalResponse response) {
        const bool confirmed = response == NSAlertFirstButtonReturn;
        const bool peer = ::getppid() == parentPid && peerCurrent(epoch, parentPid);
        if (confirmed && peer)
        {
            auto token = rows->confirmFromNativeMenu(choices, epoch, true, true);
            rows->retire();
            returned(std::move(token));
        }
        else
        {
            rows->retire();
            [choices removeAllItems];
            returned({});
        }
    }];
    return true;
}
}

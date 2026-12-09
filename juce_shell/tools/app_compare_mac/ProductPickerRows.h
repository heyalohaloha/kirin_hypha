#pragma once

#include "ProductPickerAppKit.h"
#include <vector>

namespace hypha::app_compare::mac
{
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
    };

    ProductPickerRows() = default;
    ProductPickerRows(const ProductPickerRows&) = delete;
    ProductPickerRows& operator=(const ProductPickerRows&) = delete;

    bool open(std::uint64_t epoch, int helper, int host,
              NSArray<NSRunningApplication*>* regularApps,
              bool explicitChoose, bool currentAuthenticatedPeer)
    {
        if (! [NSThread isMainThread] || ! explicitChoose || ! currentAuthenticatedPeer
            || epoch <= lastEpoch || helper <= 1 || host <= 1 || helper == host)
            return false;
        retire();
        lastEpoch = epoch;
        helperPid = helper;
        hostPid = host;
        for (NSRunningApplication* app in regularApps)
        {
            const auto shown = readRegularPickerApplication(app, helperPid, hostPid);
            auto* name = app.localizedName;
            if (shown.pid > 1 && name.length != 0)
                rows.push_back({app, name, shown});
        }
        if (rows.empty())
            return false;
        selection.open(epoch);
        return true;
    }

    // Populate only from the explicit main-thread chooser action. A native
    // menu carries row indices; its display labels never select a process.
    bool populateNativeMenu(NSPopUpButton* control, std::uint64_t epoch,
                            int helper, int host, bool explicitChoose,
                            bool currentAuthenticatedPeer)
    {
        if (! [NSThread isMainThread] || control == nil || ! explicitChoose)
            return false;
        [control removeAllItems];
        [control addItemWithTitle:NSLocalizedString(@"Choose an app", nil)];
        control.lastItem.enabled = NO;
        if (! currentAuthenticatedPeer)
        {
            retire();
            return false;
        }
        if (! open(epoch, helper, host, NSWorkspace.sharedWorkspace.runningApplications,
                   explicitChoose, currentAuthenticatedPeer))
            return false;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const auto& row = rows[i];
            // NSMenu's addItemWithTitle may collapse equal titles. Distinct
            // live instances must keep separate rows and explicit choices.
            NSString* title = [NSString stringWithFormat:@"%@ (%d)", row.displayName, row.shown.pid];
            [control addItemWithTitle:title];
            control.lastItem.tag = static_cast<NSInteger>(i + 1);
        }
        [control selectItemAtIndex:0];
        return true;
    }

    PickerChosenSource confirmFromNativeMenu(NSPopUpButton* control, std::uint64_t epoch,
                                              bool explicitUserConfirmation,
                                              bool currentAuthenticatedPeer) noexcept
    {
        if (! [NSThread isMainThread] || control == nil)
            return {};
        const NSInteger tag = control.selectedItem.tag;
        if (! currentAuthenticatedPeer)
        {
            retire();
            [control removeAllItems];
            return {};
        }
        if (! explicitUserConfirmation || tag <= 0 || epoch != lastEpoch)
            return {};
        auto chosen = confirm(epoch, static_cast<std::size_t>(tag - 1),
                              explicitUserConfirmation, currentAuthenticatedPeer);
        [control removeAllItems];
        return chosen;
    }

    std::size_t size() const noexcept { return [NSThread isMainThread] ? rows.size() : 0; }
    NSString* label(std::size_t row) const noexcept
    {
        return [NSThread isMainThread] && row < rows.size() ? rows[row].displayName : nil;
    }

    // UI should call this only from its explicit confirmation action, not
    // when inserting items, focusing the first row, or processing IPC.
    PickerChosenSource confirm(std::uint64_t epoch, std::size_t row,
                            bool explicitUserConfirmation, bool currentAuthenticatedPeer) noexcept
    {
        if (! [NSThread isMainThread] || epoch != lastEpoch)
            return {};
        if (! currentAuthenticatedPeer)
        {
            retire();
            return {};
        }
        if (! explicitUserConfirmation)
            return {};
        const auto chosen = row < rows.size()
            ? consumeProductPickerRow(selection, epoch, rows[row].app, rows[row].shown, helperPid, hostPid)
            : ProcessIdentity {};
        const auto parent = hostPid;
        retire();
        if (chosen.pid <= 1)
            return {};
        return PickerChosenSource(chosen, epoch, parent);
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
    std::vector<DisplayRow> rows;
    ProductPickerSelection selection;
    std::uint64_t lastEpoch = 0;
    int helperPid = 0, hostPid = 0;
};
}

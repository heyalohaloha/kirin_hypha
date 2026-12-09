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

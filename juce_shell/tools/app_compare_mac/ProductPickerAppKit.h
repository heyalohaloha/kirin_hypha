#pragma once

#import <AppKit/AppKit.h>
#include "ProductPickerSelection.h"

namespace hypha::app_compare::mac
{
// Read-only AppKit adapter for a signed product helper's future chooser.
// Only the explicit, authenticated chooser action may call these on the main
// thread. No enumeration is performed here and no capture permission is read.
inline ProcessIdentity readRegularPickerApplication(NSRunningApplication* application,
                                                    int helperPid, int hostPid) noexcept
{
    if (! [NSThread isMainThread] || application == nil || application.terminated
        || application.activationPolicy != NSApplicationActivationPolicyRegular
        || helperPid <= 1 || hostPid <= 1)
        return {};
    const auto pid = application.processIdentifier;
    if (pid <= 1 || pid == helperPid || pid == hostPid)
        return {};
    const auto current = identifyProcess(pid);
    // The represented NSRunningApplication is the displayed row, not a
    // brand/bundle ID or a freshly located replacement with the same PID.
    if (current.pid != pid || application.terminated || application.processIdentifier != pid)
        return {};
    return current;
}

inline ProcessIdentity consumeProductPickerRow(ProductPickerSelection& selection,
                                               std::uint64_t epoch,
                                               NSRunningApplication* representedRow,
                                               ProcessIdentity displayedIdentity,
                                               int helperPid, int hostPid) noexcept
{
    if (! [NSThread isMainThread])
        return {};
    const auto current = readRegularPickerApplication(representedRow, helperPid, hostPid);
    return selection.select(epoch, displayedIdentity, current, helperPid, hostPid,
                            true, current.pid > 1);
}
}

#pragma once

#include "SelectedProcessTap.h"

namespace hypha::app_compare::mac
{
// Used only by the product picker, on its UI owner. Stores no app names,
// identifiers or settings. Entry identity is recorded when a row is shown.
class ProductPickerSelection final
{
public:
    constexpr void open(std::uint64_t epoch) noexcept
    {
        if (epoch <= generation)
            return;
        generation = epoch;
        available = true;
    }

    constexpr void cancel() noexcept { available = false; }

    // No selection from a CLI value, recent choice, remote message or label.
    // The caller must supply the clicked displayed row and a fresh same-user
    // lookup of that row's identity; a malformed click still consumes the
    // opportunity. Selection is not permission and never starts a tap.
    constexpr ProcessIdentity select(std::uint64_t epoch, ProcessIdentity displayed,
                           ProcessIdentity sameUserNow, int helperPid, int hostPid,
                           bool explicitRowClick, bool stillRegularApplication) noexcept
    {
        if (! available || epoch == 0 || epoch != generation || ! explicitRowClick)
            return {};
        available = false;
        if (! stillRegularApplication || helperPid <= 1 || hostPid <= 1
            || displayed.pid == helperPid || displayed.pid == hostPid
            || ! sameRegularProcess(displayed, sameUserNow))
            return {};
        return sameUserNow;
    }

private:
    // launchd may be the real parent of an ordinary app. This product check
    // must not replace sameOwnedProcess, which requires a non-launchd QA owner.
    static constexpr bool sameRegularProcess(ProcessIdentity shown, ProcessIdentity current) noexcept
    {
        return shown.pid > 1 && shown.parentPid > 0 && shown.birthSeconds != 0
            && shown.birthMicroseconds < 1'000'000 && shown.pid == current.pid
            && shown.parentPid == current.parentPid && shown.birthSeconds == current.birthSeconds
            && shown.birthMicroseconds == current.birthMicroseconds;
    }
    std::uint64_t generation = 0;
    bool available = false;
};
}

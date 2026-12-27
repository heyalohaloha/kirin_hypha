#pragma once
#include "../src/measure/AutoEndCopy.h"
// Logic 2026-12-25 13:28: after "the pair changed", a check press that ended without a reason
// of its own replaced it with "the cause could not be identified". Included by
// StoppedMeasurementScope.h after StoppedReobserveCases.h.
inline void verifyCheckPressKeepsStopReason()
{
    using Cause = hypha::signal_product::wait_cause::Cause;
    using Stage = hypha::measure_face::SessionStage;
    const auto code = [] (Cause c) { return static_cast<std::uint8_t> (c); };
    hypha::measure_face::AutoSnapshot list;
    list.run = list.autoObservedRun = 7;
    list.measured = 23;
    list.stage = Stage::stopped;
    list.noteEnd (code (Cause::peersChanged), 0);
    for (int press = 0; press < 3; ++press)
    {
        list.forgetEnd();
        require (! list.ended && ! list.checkRefused, "a new press clears the reason on screen");
        require (list.knowsAutoInterruption (false, 0, false, 8), "another waiting offer replaces the listed run");
        list.noteEnd (code (Cause::none), 0);
        require (list.ended && list.endCause == code (Cause::peersChanged) && list.checkRefused,
                 "a check press without a reason of its own keeps why the list stopped");
    }
    list.forgetEnd();
    list.noteEnd (code (Cause::witness), 0);
    require (list.endCause == code (Cause::witness) && ! list.checkRefused, "a named reason is said");
    list.forgetEnd();
    list.measured = 24;
    list.noteEnd (code (Cause::none), 0);
    require (list.endCause == code (Cause::none) && ! list.checkRefused,
             "a press that measured something does not borrow an older reason");

    hypha::measure_face::AutoSnapshot byUser;
    byUser.run = 9; byUser.measured = 2;
    byUser.noteEnd (code (Cause::userStop), 0);
    byUser.forgetEnd();
    byUser.noteEnd (code (Cause::none), 0);
    require (byUser.endCause == code (Cause::none) && ! byUser.checkRefused, "the user's own Stop is not repeated");

    hypha::measure_face::AutoSnapshot otherList;
    otherList.run = 11; otherList.measured = 23;
    otherList.noteEnd (code (Cause::peersChanged), 0);
    otherList.forgetEnd();
    otherList.run = 12;
    otherList.noteEnd (code (Cause::none), 0);
    require (! otherList.checkRefused, "another list does not borrow the reason");
    require (hypha::measure_face::autoEndCheckRefused (true).isNotEmpty()
             && hypha::measure_face::autoEndCheckRefused (false).isNotEmpty(), "both languages say it");
    std::printf ("check press: the stop reason is kept\n");
}

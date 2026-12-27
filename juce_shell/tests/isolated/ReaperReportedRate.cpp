#include "../../src/live_compare/ReaperReportedRate.h"
using hypha::live_compare::reaperRateEquals;
using hypha::live_compare::reaperDeviceNamed;
// Read from REAPER 7.71 on macOS (CoreAudio) on 2026-12-23: MODE answers true with "".
static_assert (reaperDeviceNamed (true, "", "CoreAudio BlackHole 2ch", false));
static_assert (! reaperDeviceNamed (false, "", "CoreAudio BlackHole 2ch", false));
static_assert (! reaperDeviceNamed (true, "", "", false));
static_assert (reaperDeviceNamed (true, "WASAPI", "Speakers", true));
static_assert (! reaperDeviceNamed (true, "", "Speakers", true));
static_assert (reaperRateEquals ("48000", 48000));
static_assert (reaperRateEquals ("48000.0", 48000));
static_assert (reaperRateEquals ("48000.000", 48000));
static_assert (reaperRateEquals ("048000", 48000));
static_assert (!reaperRateEquals ("48000.", 48000));
static_assert (!reaperRateEquals ("48000.0.5", 48000));
static_assert (!reaperRateEquals (".48000", 48000));
static_assert (!reaperRateEquals ("48000.1", 48000));
static_assert (!reaperRateEquals ("48000x", 48000));
static_assert (!reaperRateEquals ("4.8e4", 48000));
static_assert (!reaperRateEquals ("44100", 48000));
static_assert (!reaperRateEquals (" 48000", 48000));
static_assert (!reaperRateEquals ("48000 ", 48000));
static_assert (!reaperRateEquals ("", 48000));
static_assert (!reaperRateEquals ("99999999999999999999990", 48000));
static_assert (!reaperRateEquals ("0", 48000));
static_assert (!reaperRateEquals ("48000.00.", 48000));
static_assert (reaperRateEquals ("048000.000", 48000));
static_assert (!reaperRateEquals ("0", 0));
int main() {}

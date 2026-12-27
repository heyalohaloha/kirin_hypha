#include "../../src/measure/MeasureUnsupportedCopy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using hypha::measure_face::showUnverifiedStoppedCopy;
int main()
{
    unsigned assertions = 0;
    for (const auto* reason : { "BLOCKED BUFFER", "BLOCKED BUFFER SOURCE", "BLOCKED CLOCK", "BLOCKED AU TRANSPORT",
         "BLOCKED STUDIO PRO DEVICE BUFFER", "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY", "BLOCKED STUDIO NO RECENT PROCESSING",
         "BLOCKED REAPER DEVICE BUFFER", "BLOCKED REAPER FAMILY", "BLOCKED AAX TRANSPORT UNCONFIRMED",
         "BLOCKED AAX PLAYBACK ENGINE", "BLOCKED AAX MAC OUTPUT BUFFER", "BLOCKED WIN SIGNAL FAMILY", "BLOCKED ADMISSION",
         "BLOCKED CONTROL", "BLOCKED NO PRE CHOSEN", "BLOCKED NO PRE FOUND" })
    {
        assert (showUnverifiedStoppedCopy (true, true, reason));
        assert (hypha::measure_face::substituteUnverifiedStoppedCopy (true, true, reason));
        assert (!hypha::measure_face::substituteUnverifiedStoppedCopy (false, true, reason));
        assert (!hypha::measure_face::substituteUnverifiedStoppedCopy (true, false, reason));
        assertions += 3;
        assert (!showUnverifiedStoppedCopy (false, true, reason));
        assert (!showUnverifiedStoppedCopy (true, false, reason));
        assertions += 3;
    }
    for (const auto* reason : { "BLOCKED SIGNAL OUTPUT", "BLOCKED OUTPUT", "BLOCKED PLAYING", "BLOCKED AU LOGIC PLAYING",
         "BLOCKED AAX RECORDING OR BYPASS", "BLOCKED OFFLINE RENDER", "BLOCKED STOPPED PAIR", "BLOCKED PRE UNAVAILABLE", "BLOCKED PRE NOT RUNNING",
         "BLOCKED IDENTITY", "BLOCKED PLAN", "TAIL ACTIVE", "STOP / LEAK", "BLOCKED LOGIC PRE CHECK NOT QUIET", "PRESS BODY", "" })
    {
        assert (!showUnverifiedStoppedCopy (true, true, reason));
        ++assertions;
    }
    std::printf ("%u presentation assertions passed\n", assertions);
}

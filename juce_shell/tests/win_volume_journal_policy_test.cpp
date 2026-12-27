// Audit soundsafe1 16-19 and 23. Portable: the COM side needs a Windows build.
#include "../src/app_compare/PostAppWinRecoveryPolicy.h"
#include <cstdio>

int main()
{
    using namespace hypha::app_compare::win_direct;
    const auto check = [] (bool ok, const char* what) { if (! ok) std::printf ("FAIL %s\n", what); return ok; };
    bool ok = true;
    // 16: an older process of the same app is never raised, one ULP is accepted.
    const Process older { 10, 100 }, newer { 11, 300 };
    ok &= check (! startedLater (older, laterLine (200, 250, 90)), "older process");
    ok &= check (startedLater (newer, laterLine (200, 350, 90)), "known end is the line");
    ok &= check (! startedLater (newer, laterLine (0, 350, 90)), "unknown end: after the write");
    ok &= check (nearReduced (reduced) && nearReduced (std::nextafter (reduced, 1.f))
                 && ! nearReduced (0.00011f) && ! nearReduced (0.f), "lowered value");
    ok &= check (freshChoice (1) == Fresh::raise && freshChoice (2) == Fresh::byHand
                 && freshChoice (0) == Fresh::none, "candidates");
    // 17: once a sibling was restored, what is seen says nothing about this record.
    ok &= check (! obsolete (true, true, true, true), "held record stays");
    ok &= check (! obsolete (false, false, false, true), "another level, two records");
    ok &= check (obsolete (true, false, false, true) && obsolete (false, false, true, false), "settled");
    // 18
    ok &= check (recordsFit (1, 31) && ! recordsFit (1, 32) && ! recordsFit (33, 0), "no record is dropped");
    // 19: a changed but well formed value is found, the old form still reads.
    const std::string body = "[{\"level\": 0.25}]";
    auto text = sealed (body);
    std::string out; bool had = false;
    ok &= check (unseal (text, out, had) && had && out == body, "seal");
    text.replace (text.find ("0.25"), 4, "0.75");
    ok &= check (! unseal (text, out, had), "changed value");
    ok &= check (! unseal (sealed (body).substr (0, sealed (body).size() - 3), out, had), "cut seal");
    ok &= check (unseal (body, out, had) && ! had && out == body, "old form");
    // 23
    MixedGain mixed;
    ok &= check (! mixed.observe (0, true) && ! mixed.observe (999, true) && mixed.observe (1000, true), "one second");
    ok &= check (! mixed.observe (1001, false) && ! mixed.observe (1500, true), "restarts");
    if (ok) std::printf ("win volume journal policy: PASS\n");
    return ok ? 0 : 1;
}

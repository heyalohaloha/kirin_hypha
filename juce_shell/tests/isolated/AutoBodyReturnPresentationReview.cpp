#include "../../src/measure/AutoBodyReturnPresentation.h"
#include <cstdlib>
#include <iostream>

using namespace hypha::measure_face;
using T = AutoBodyReturnPresentation;
using E = AutoBodyPcmEvidence;
static int count = 0;
static void check (bool passed, const char* label)
{
    if (!passed) { std::cerr << label << '\n'; std::exit(1); }
    ++count;
}

int main()
{
    check (classifyAutoBodyPcm (true, {}, false) == E::unobserved, "accepted only, no frame observation");
    check (classifyAutoBodyPcm (true, {}, true) == E::unobserved, "closed capture with no explicit count is not zero");
    check (classifyAutoBodyPcm (false, 0, true) == E::unobserved, "wrong attempt zero");
    check (classifyAutoBodyPcm (false, 32, true) == E::unobserved, "wrong attempt positive");
    check (classifyAutoBodyPcm (true, 0, false) == E::unobserved, "interim zero");
    check (classifyAutoBodyPcm (true, 0, true) == E::confirmedNone, "explicit same-attempt terminal zero");
    check (classifyAutoBodyPcm (true, 32, false) == E::observed, "explicit same-attempt positive");

    const T::View prior {0, 66, false, true, false, true};
    const T::View interim {0, 67, false, true, false, false};
    const T::View first {0, 68, false, true, true, false};
    T view;
    check (!view.observe (1, first), "offer alone is not attempted Body");
    view.acceptedLocalBody (1, prior);
    check (!view.showing() && !view.observe (1, prior), "acknowledgment and old snapshot not an end");
    check (!view.observe (1, interim), "preparing/standby alone is not return");
    check (view.observe (1, first) && view.showing(), "accepted Body followed by new first confirmation, no result");
    check (!view.observe (1, first) && view.showing(), "same snapshot must not raise repeated notice");
    auto blocked = first; blocked.stopReason = true;
    auto running = first; running.preparation = false;
    check (view.showing (first) && !view.showing (blocked) && !view.showing (running),
           "a present stop reason or running stage is read before the note about the last run");
    auto differentRun = first;
    differentRun.run = 44;
    check (!view.observe (1, differentRun) && !view.showing(), "another run clears previous message");
    view.acceptedLocalBody (1, prior);
    check (!view.observe (2, first) && !view.showing(), "separate mode epoch does not complete this UI sequence");
    view.acceptedLocalBody (1, prior);
    auto withResult = first;
    withResult.hasResult = true;
    check (!view.observe (1, withResult) && !view.showing(), "preserve visibly existing results; never say nothing saved");
    auto historical = prior;
    historical.hasResult = true;
    view.acceptedLocalBody (1, historical);
    check (!view.observe (1, first), "historic result must not be eroded by a new preparation hint");
    auto confirmOnly = prior;
    confirmOnly.offeredBody = false;
    view.acceptedLocalBody (1, confirmOnly);
    check (!view.observe (1, first), "accepted confirmation stage is not Body");
    view.acceptedLocalBody (1, prior);
    view.clear();
    check (!view.observe (1, first), "explicit stop or view retire leaves no misleading completion message");
    check (T::firstCheck (u8"PRESS 1 · -60 dBFS"), "normal first confirmation");
    check (!T::firstCheck (u8"PRESS 3 · -20 dBFS") && !T::firstCheck ("PRESS"), "later stages not first confirmation");
    if (count != 21) return 1;
    std::cout << "N1599 normal presentation and evidence cases " << count << "/21 PASS\n";
}

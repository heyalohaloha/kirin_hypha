#include "../../src/app_compare/WinAppCaptureTerminal.h"
#include <cassert>
#include <iostream>
int main()
{
    using namespace hypha::app_compare;
    assert (winStoppedSubmission (false, false) == WinCaptureEnd::sourceExited);
    assert (winStoppedSubmission (false, true) == WinCaptureEnd::unavailable);
    assert (winStoppedSubmission (true, true) == WinCaptureEnd::stopped);
    assert (winStoppedSubmission (true, false) == WinCaptureEnd::stopped);
    static_assert (winStoppedSubmission (false, true, true) == WinCaptureEnd::timeout);
    static_assert (winStoppedSubmission (true, true, true) == WinCaptureEnd::stopped);
    static_assert (winStoppedSubmission (false, false, true) == WinCaptureEnd::sourceExited);
    std::cout << "7 explicit cancellation/disappearance/invalid-input terminal cases\n";
}

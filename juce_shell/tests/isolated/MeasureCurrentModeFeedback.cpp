#include "signal/MeasureAdmissionFeedback.h"
#include <cassert>
using hypha::signal_product::stoppedAdmissionFeedbackForMode;
int main()
{
    constexpr auto windows = "BLOCKED AAX PLAYBACK ENGINE", mac = "BLOCKED AAX MAC OUTPUT BUFFER";
    constexpr auto transport = "BLOCKED AAX TRANSPORT UNCONFIRMED";
    static_assert(stoppedAdmissionFeedbackForMode(0,mac,windows)==mac);
    static_assert(stoppedAdmissionFeedbackForMode(2,mac,windows)==windows);
    assert(stoppedAdmissionFeedbackForMode(2,windows,transport)==transport);
    assert(stoppedAdmissionFeedbackForMode(2,windows,"previous result")=="BLOCKED ADMISSION");
    assert(stoppedAdmissionFeedbackForMode(0,"previous AUTO result",windows)=="BLOCKED ADMISSION");
    assert(stoppedAdmissionFeedbackForMode(1,windows,mac)=="BLOCKED ADMISSION");
    assert(stoppedAdmissionFeedbackForMode(2,"",mac)==mac);
}

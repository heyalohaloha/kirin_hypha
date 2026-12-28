#include "../src/HyphaLiveDeltaFramePoll.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
void require (bool yes, const char* what)
{
    if (! yes) { std::cerr << what << '\n'; std::exit (1); }
}

KirinObservatoryFrame playingFrame()
{
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.comparison_state = KIRIN_COMPARISON_STATE_ACTIVE;
    frame.comparison_reason = KIRIN_COMPARISON_REASON_NONE;
    frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
    frame.meter.measurement_epoch = 3;
    frame.meter.generation = 4;
    frame.meter.observed_frames = frame.meter.active_frames = 192000;
    frame.delta_available = 1;
    frame.delta.true_peak = -3.9;
    frame.delta.crest = 0.7;
    return frame;
}
}

int main()
{
    using hypha::observatory::pollLiveDeltaFrame;
    auto frame = playingFrame();
    require (pollLiveDeltaFrame (frame, [] (auto& out)
    {
        // A busy FFI poll writes only local facts, including the new meter.
        out.meter.measurement_epoch++;
        out.meter.observed_frames = out.meter.active_frames = 19200;
        out.meter.true_peak = -12.0;
        return true;
    }), "absolute meter remains available during changed-epoch busy");
    require (frame.delta_available == 0 && std::isnan (frame.delta.true_peak) && std::isnan (frame.delta.crest),
             "busy restart must not attach stale TP/CREST to the new local meter");
    require (frame.meter.measurement_epoch == 4 && frame.meter.true_peak == -12.0
             && frame.comparison_state == KIRIN_COMPARISON_STATE_PREPARING,
             "local measurements and comparison warm-up remain separate");

    require (pollLiveDeltaFrame (frame, [] (auto& out)
    {
        out.meter.generation++;
        out.delta_available = 1; // A complete fresh packet can prove short but not long.
        out.delta.true_peak = -3.0;
        out.delta.crest = 0.0;
        out.delta.lufs_s = std::numeric_limits<double>::quiet_NaN();
        return true;
    }), "fresh packet accepted");
    require (frame.delta_available == 1 && frame.delta.true_peak == -3.0 && frame.delta.crest == 0.0
             && std::isnan (frame.delta.lufs_s), "fresh TP/CREST must not wait for the 3 s short-term loudness");

    require (pollLiveDeltaFrame (frame, [] (auto& out)
    {
        out.meter.observed_frames += 4800;
        out.meter.active_frames += 4800;
        return true;
    }) && frame.delta_available == 1 && frame.delta.true_peak == -3.0, "same-run busy still retains numbers");

    require (pollLiveDeltaFrame (frame, [] (auto& out)
    {
        out.meter.observed_frames = 4800;
        out.meter.active_frames = 4800;
        return true;
    }) && frame.delta_available == 0, "a backwards observation cannot borrow old comparisons");

    frame = playingFrame();
    require (pollLiveDeltaFrame (frame, [] (auto& out)
    {
        out.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
        return true;
    }) && frame.delta_available == 0, "an inactive meter cannot borrow old comparisons");

    frame = playingFrame();
    require (! pollLiveDeltaFrame (frame, [] (auto&) { return false; })
             && frame.delta_available == 1, "failed poll never exports the private non-boolean marker");
    std::cout << "B17 LEVEL restart: changed epoch, fresh short, same run, backwards count, stop, failed poll PASS\n";
}

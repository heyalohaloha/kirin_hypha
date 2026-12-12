#include "Controller.h"
#include <algorithm>
#include <limits>

namespace hypha::u07q
{
void Controller::finish (Run& run)
{
    // Writers append only. Read the committed prefix, even on interruption.
    const auto sizeA = run.a.committed.load(), sizeB = run.b.committed.load();
    const auto a = sizeA ? run.a.first : 0;
    const auto b = sizeB ? run.b.first : 0;
    const auto channels = run.expected[post].channels;
    const auto first = std::max (a, b);
    const auto end = std::min (a + static_cast<std::int64_t> (sizeA / channels),
                               b + static_cast<std::int64_t> (sizeB / channels));
    auto* data = request.getDynamicObject();
    data->setProperty ("a_first_frame", juce::int64 (a));
    data->setProperty ("b_first_frame", juce::int64 (b));
    data->setProperty ("m_first_frame", juce::int64 (measureStart));
    data->setProperty ("last_pre_callback_ns", juce::int64 (run.lastWrite.load()));
    data->setProperty ("last_mute_callback_ns", juce::int64 (run.lastMute.load()));
    data->setProperty ("clock", run.expected[post].wrapper == 1 ? "AU render"
                                    : run.expected[post].wrapper == 2 ? "VST3 continuous" : "AAX DAE");
    data->setProperty ("pressed_ns", juce::int64 (openedAt));
    data->setProperty ("released_ns", juce::int64 (live_compare::callbackWallNanos()));
    data->setProperty ("peak_dbfs", stage == 0 ? -60 : stage == 1 ? -40 : -20);
    data->setProperty ("kind", stage < 4 ? "safety" : "repeat");
    data->setProperty ("pcm", "interleaved little endian float32");
    data->setProperty ("interrupted", run.failed.load());
    auto save = [&] (const char* name, const float* pcm, std::size_t length)
    {
        return length && pcm && directory.getChildFile (name).replaceWithData (pcm, length * sizeof (float));
    };
    bool saved = save ("A.f32", run.a.pcm.data(), sizeA);
    saved &= save ("B.f32", run.b.pcm.data(), sizeB);
    saved &= save ("M.f32", measured, samples);
    juce::String log ("event,tick_ns,render,frames,written\n");
    bool wrote = false, cleared = false;
    for (auto& receipt : trace)
    {
        wrote |= receipt.event == receipts::Event::preWrote;
        cleared |= receipt.event == receipts::Event::postClearAndCaptured;
        log << int (receipt.event) << "," << juce::int64 (receipt.tickNanos) << ","
            << juce::int64 (receipt.position) << "," << int (receipt.frames) << ","
            << int (receipt.written) << "\n";
    }
    saved &= directory.getChildFile ("callbacks.csv").replaceWithText (log, false, false, "\n");
    int verdict = 0;
    if (saved && wrote && cleared && started && ! run.failed.load() && first < end)
        verdict = api.conclude (session.get(), run.owner.get(), run.a.pcm.data() + (first - a) * channels,
            run.b.pcm.data() + (first - b) * channels, static_cast<std::size_t> (end - first) * channels,
            first, end);
    data->setProperty ("status", verdict == 2 ? "series captured, review required"
        : verdict == 1 ? "take captured" : "incomplete or interrupted");
    if (! directory.getChildFile ("evidence.json").replaceWithText (
            juce::JSON::toString (request), false, false, "\n")) verdict = 0;
    if (verdict) ++stage;
    if (verdict != 1) session.reset();
    if (! verdict) stage = 0;
    message = verdict == 2 ? "U07Q | 3 repeats saved. Review required"
            : verdict == 1 ? "U07Q | Saved. Prepare next"
            : "U07Q | Incomplete. Check evidence";
}
}

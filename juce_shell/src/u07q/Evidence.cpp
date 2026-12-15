#include "Controller.h"
#include "../AtomicFile.h"
#include <algorithm>
#include <juce_cryptography/juce_cryptography.h>

namespace hypha::u07q
{
namespace
{
void describe (Run& run, juce::DynamicObject& data)
{
    static constexpr const char* reasons[] {
        "none", "revoked or clock lost", "stop", "pair changed", "expired",
        "receipt gap", "capture lost", "no PRE write", "format or clock changed",
        "A discontinuity", "B leak or discontinuity", "record", "offline", "bypass",
        "transport", "other output", "missing project position", "project position changed"
    };
    const auto code = run.reason.load();
    data.setProperty ("stop_reason", code < 18 ? reasons[code] : "unknown");
    if (run.relative.ticket)
    {
        data.setProperty ("clock", "stopped-relative");
        data.setProperty ("clock_epoch", juce::int64 (run.binding.epoch));
        data.setProperty ("relative_ticket", juce::int64 (run.relative.ticket));
        data.setProperty ("relative_base", juce::int64 (run.relative.base));
    }
    data.setProperty ("fault_callback_ns", juce::int64 (run.interruptedAt.load()));
    const auto blocked = run.firstBlockedPre.load();
    if (blocked != UINT64_MAX) data.setProperty ("first_blocked_pre_frame", juce::int64 (blocked));
    data.setProperty ("last_pre_callback_ns", juce::int64 (run.lastWrite.load()));
    data.setProperty ("last_mute_callback_ns", juce::int64 (run.lastMute.load()));
    data.setProperty ("mute_end_frame", juce::int64 (run.muteEnd.load()));
}
}

// A changed buffer or removed plug-in may prevent the old tail from
// ever releasing. Preserve partial evidence without declaring completion.
void Controller::snapshotInterruption (Run& run)
{
    auto* data = request.getDynamicObject();
    describe (run, *data);
    data->setProperty ("pressed_ns", juce::int64 (openedAt));
    data->setProperty ("status", "interrupted, no release proof");
    partial = std::async (std::launch::async, [pin = self.assigned, dir = directory,
                                               metadata = request.clone()] () mutable {
        auto save = [&] (Tap& tap, const char* name, const char* key)
        {
            const auto length = tap.committed.load();
            if (length && storage::writeData (dir.getChildFile (name), tap.pcm.data(), length * sizeof (float)))
                metadata.getDynamicObject()->setProperty (key, juce::int64 (tap.first));
        };
        save (pin->a, "A.f32", "a_first_frame");
        save (pin->b, "B.f32", "b_first_frame");
        storage::writeText (dir.getChildFile ("evidence.json"), juce::JSON::toString (metadata), false, false, "\n");
    });
}

// Move both the capture owner and the receipt list to one non-RT worker.
// Neither job holds a processor pointer. Unloading joins the futures.
void Controller::finish()
{
    Report report { self.assigned, std::move (session), directory, std::move (request), std::move (trace),
                    measured, samples, measureStart, openedAt, stage, started };
    message = "U07Q | Saving";
    pending = std::async (std::launch::async, [job = std::move (report), generation = seen,
                                               previous = std::move (partial)] () mutable {
        if (previous.valid()) previous.wait();
        const auto verdict = job.write();
        return Result { std::move (job.session), verdict, generation, job.pin->binding.plan,
                        job.committedEnd, job.pin->relative.project.load(), job.stage };
    });
}

int Controller::Report::write()
{
    auto& run = *pin;
    // Writers append only. Read the committed prefix, even on interruption.
    const auto sizeA = run.a.committed.load(), sizeB = run.b.committed.load();
    const auto a = sizeA ? run.a.first : 0;
    const auto b = sizeB ? run.b.first : 0;
    const auto channels = run.expected[post].channels;
    const auto first = std::max (a, b);
    auto end = std::min (a + static_cast<std::int64_t> (sizeA / channels),
                         b + static_cast<std::int64_t> (sizeB / channels));
    if (run.relative.ticket)
    {
        const auto closed = run.relative.sealed.load();
        if (run.relative.ticket != run.binding.run || run.binding.plan != run.binding.clock
            || run.binding.preparation != run.binding.epoch || run.binding.plan != run.binding.epoch
            || ! run.relative.qualified.load() || closed <= run.relative.base
            || first < static_cast<std::int64_t> (run.relative.base)
            || (stage == 0) != (run.relative.base == 0)) run.abort();
        end = std::min (end, static_cast<std::int64_t> (closed));
        if (end <= first || end != static_cast<std::int64_t> (closed)
            || run.relative.aEnd.load() != closed || run.relative.bEnd.load() != closed) run.abort();
        // Carry the observed boundary, not a shortened overlap of saved buffers.
        committedEnd = closed;
    }
    auto* data = request.getDynamicObject();
    data->setProperty ("a_first_frame", juce::int64 (a));
    data->setProperty ("b_first_frame", juce::int64 (b));
    data->setProperty ("m_first_frame", juce::int64 (measureStart));
    describe (run, *data);
    if (run.relative.ticket)
    {
        data->setProperty ("relative_closed", juce::int64 (committedEnd));
        data->setProperty ("relative_overlap_end", juce::int64 (end));
    }
    data->setProperty ("clock", run.relative.ticket ? "stopped-relative"
                                    : run.expected[post].wrapper == 1 ? "AU render"
                                    : run.expected[post].wrapper == 2 ? "VST3 continuous" : "AAX DAE");
    data->setProperty ("pressed_ns", juce::int64 (openedAt));
    data->setProperty ("released_ns", juce::int64 (run.releasedAt.load()));
    data->setProperty ("peak_dbfs", stage == 0 ? -60 : stage == 1 ? -40 : stage == 2 ? -20 : int (request["pin"]["peak_dbfs"]));
    data->setProperty ("kind", stage < 4 ? "safety" : "repeat");
    data->setProperty ("pcm", "interleaved little endian float32");
    data->setProperty ("interrupted", run.failed.load());
    auto save = [&] (const char* name, const float* pcm, std::size_t length)
    {
        return length && pcm && storage::writeData (directory.getChildFile (name), pcm, length * sizeof (float));
    };
    bool saved = save ("A.f32", run.a.pcm.data(), sizeA);
    saved &= save ("B.f32", run.b.pcm.data(), sizeB);
    saved &= save ("M.f32", measured, samples);
    juce::String log (run.relative.ticket ? "event,tick_ns,relative_frame,frames,written\n"
                                          : "event,tick_ns,render,frames,written\n");
    bool wrote = false, cleared = false;
    for (auto& receipt : trace)
    {
        wrote |= receipt.event == receipts::Event::preWrote;
        cleared |= receipt.event == receipts::Event::postClearAndCaptured;
        log << int (receipt.event) << "," << juce::int64 (receipt.tickNanos) << ","
            << juce::int64 (receipt.position) << "," << int (receipt.frames) << ","
            << int (receipt.written) << "\n";
    }
    saved &= storage::writeText (directory.getChildFile ("callbacks.csv"), log, false, false, "\n");
    for (auto name : { "A.f32", "B.f32", "M.f32", "callbacks.csv" })
    {
        const auto file = directory.getChildFile (name);
        if (file.getSize() <= 0) { saved = false; continue; }
        data->setProperty (juce::String (name) + "_sha256", juce::SHA256 (file).toHexString());
    }
    int verdict = 0;
    TapAudit audit;
    data->setProperty ("tap_inputs_saved", saved);
    data->setProperty ("conclude_called", false);
    if (saved && wrote && cleared && started && ! run.failed.load() && first < end
        && run.releasedAt.load() != 0 && run.muteEnd.load() != 0 && static_cast<Word> (end) >= run.muteEnd.load())
    {
        data->setProperty ("conclude_called", true);
        verdict = concludeWithAudit (session.get(), run.owner.get(), run.a.pcm.data() + (first - a) * channels,
            run.b.pcm.data() + (first - b) * channels, static_cast<std::size_t> (end - first) * channels,
            first, end, &audit);
        static constexpr const char* states[] { "not reached", "invalid span", "B not silent",
                                                "A mismatch", "taps match" };
        data->setProperty ("tap_check", audit.state < 5 ? states[audit.state] : "unknown");
        if (audit.state >= 2 && audit.state <= 4)
        {
            data->setProperty ("tap_overlap_first_frame", juce::int64 (first));
            data->setProperty ("a_zero_sign_changes", juce::int64 (audit.zeroSignChanges));
        }
        if (audit.state == 2 || audit.state == 3)
        {
            data->setProperty ("mismatch_frame_from_overlap_0", juce::int64 (audit.frame));
            data->setProperty ("mismatch_channel_0", juce::int64 (audit.channel));
        }
    }
    data->setProperty ("status", verdict == 2 ? "series captured, review required"
        : verdict == 1 ? "take captured" : "incomplete or interrupted");
    if (! storage::writeText (directory.getChildFile ("evidence.json"),
            juce::JSON::toString (request), false, false, "\n")) verdict = 0;
    return verdict;
}

void Controller::collectReport()
{
    if (! pending.valid() || pending.wait_for (std::chrono::seconds (0)) != std::future_status::ready) return;
    auto result = pending.get();
    const auto verdict = result.generation == revision.load() && cancellations.load() == stopGeneration
        && result.plan == plan && result.stage == stage
        && result.verdict == (stage == 6 ? 2 : 1) ? result.verdict : 0;
    if (verdict == 1)
    {
        session = std::move (result.session);
        nextBase = result.closed;
        projectSample = result.project;
    }
    else nextBase = 0;
    if (verdict) ++stage;
    if (verdict != 1) session.reset();
    if (! verdict) stage = 0;
    message = verdict == 2 ? "U07Q | 3 repeats saved. Review required"
            : verdict == 1 ? "U07Q | Saved. Prepare next"
            : "U07Q | Incomplete. Check evidence";
}
}

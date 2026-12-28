#include "../HyphaJsonText.h"
#include "../HyphaThreadName.h"
#include "Controller.h"
#include "CaptureReceiptCoverage.h"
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
    // Do not manufacture false values when the host never reported a flag.
    const auto observed = run.observedHostFlags.load (std::memory_order_relaxed);
    if (observed != 0)
    {
        auto* const facts = new juce::DynamicObject();
        if (observed & Run::observedRecord) facts->setProperty ("record", true);
        if (observed & Run::observedOffline) facts->setProperty ("offline", true);
        if (observed & Run::observedBypass) facts->setProperty ("bypass", true);
        data.setProperty ("observed_host_flags", juce::var (facts));
    }
    else
        data.removeProperty ("observed_host_flags");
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
                                               metadata = request.clone()] () mutable { ::hypha::nameThisThread ("hypha-u07q");
        auto save = [&] (Tap& tap, const char* name, const char* key)
        {
            const auto length = tap.committed.load();
            if (length && storage::writeData (dir.getChildFile (name), tap.pcm.data(), length * sizeof (float)))
                metadata.getDynamicObject()->setProperty (key, juce::int64 (tap.first));
        };
        save (pin->a, "A.f32", "a_first_frame");
        save (pin->b, "B.f32", "b_first_frame");
        storage::writeText (dir.getChildFile ("evidence.json"), hypha::json_text::toString (metadata), false, false, "\n");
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
                                               previous = std::move (partial)] () mutable { ::hypha::nameThisThread ("hypha-u07q");
        if (previous.valid()) previous.wait();
        const auto verdict = job.write();
        return Result { std::move (job.session), verdict, generation };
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
    const auto end = std::min (a + static_cast<std::int64_t> (sizeA / channels),
                               b + static_cast<std::int64_t> (sizeB / channels));
    auto* data = request.getDynamicObject();
    data->setProperty ("a_first_frame", juce::int64 (a));
    data->setProperty ("b_first_frame", juce::int64 (b));
    data->setProperty ("m_first_frame", juce::int64 (measureStart));
    describe (run, *data);
    data->setProperty ("clock", run.expected[post].wrapper == 1 ? "AU render"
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
    juce::String log ("event,tick_ns,render,frames,written,plan,preparation,pair,run,clock,epoch\n");
    for (auto& receipt : trace)
    {
        log << int (receipt.event) << "," << juce::int64 (receipt.tickNanos) << ","
            << juce::int64 (receipt.position) << "," << int (receipt.frames) << ","
            << int (receipt.written) << "," << juce::String (juce::uint64 (receipt.plan))
            << "," << juce::String (juce::uint64 (receipt.preparation)) << "," << juce::String (juce::uint64 (receipt.pair))
            << "," << juce::String (juce::uint64 (receipt.run)) << "," << juce::String (juce::uint64 (receipt.clock))
            << "," << juce::String (juce::uint64 (receipt.epoch)) << "\n";
    }
    saved &= storage::writeText (directory.getChildFile ("callbacks.csv"), log, false, false, "\n");
    for (auto name : { "A.f32", "B.f32", "M.f32", "callbacks.csv" })
    {
        const auto file = directory.getChildFile (name);
        if (file.getSize() <= 0) { saved = false; continue; }
        data->setProperty (juce::String (name) + "_sha256", juce::SHA256 (file).toHexString());
    }
    auto* binding = new juce::DynamicObject();
    binding->setProperty ("plan", juce::String (juce::uint64 (run.binding.plan)));
    binding->setProperty ("preparation", juce::String (juce::uint64 (run.binding.preparation)));
    binding->setProperty ("pair", juce::String (juce::uint64 (run.binding.pair)));
    binding->setProperty ("run", juce::String (juce::uint64 (run.binding.run)));
    binding->setProperty ("clock", juce::String (juce::uint64 (run.binding.clock)));
    binding->setProperty ("epoch", juce::String (juce::uint64 (run.binding.epoch)));
    data->setProperty ("receipt_binding", juce::var (binding));
    data->setProperty ("independent_taps", sizeA && sizeB);
    data->setProperty ("paired_clock_closed", juce::String (juce::uint64 (run.clock.closed.load())));
    data->setProperty ("paired_clock_fault", run.clock.fault.load());
    const auto coverage = capture_receipt::evaluate (trace, run.binding, openedAt, run.releasedAt.load());
    data->setProperty ("post_clear_capture_coverage", capture_receipt::label (coverage.state));
    data->setProperty ("post_clear_capture_missing_frames", juce::int64 (coverage.missingFrames()));
    data->setProperty ("pre_first_frame", juce::int64 (coverage.firstPre));
    data->setProperty ("pre_end_frame", juce::int64 (coverage.endPre));
    data->setProperty ("post_end_frame", juce::int64 (coverage.endPost));
    int verdict = 0;
    if (saved && coverage.state == capture_receipt::State::valid && started && ! run.failed.load() && first < end
        && run.releasedAt.load() != 0 && run.muteEnd.load() != 0 && static_cast<Word> (end) >= run.muteEnd.load())
        verdict = api.conclude (session.get(), run.owner.get(), run.a.pcm.data() + (first - a) * channels,
            run.b.pcm.data() + (first - b) * channels, static_cast<std::size_t> (end - first) * channels,
            first, end);
    QualificationEvidence proof;
    if (verdict && api.qualificationEvidence (session.get(), &proof) && proof.valid == 1)
    {
        auto* result = new juce::DynamicObject();
        result->setProperty ("channels", int (proof.channels));
        result->setProperty ("rate_hz", int (proof.rate));
        result->setProperty ("sync_frames", int (proof.syncFrames));
        result->setProperty ("program_frames", juce::int64 (proof.programFrames));
        result->setProperty ("a_reference_frame", juce::int64 (proof.aReferenceFrame));
        result->setProperty ("m_offset_frames", juce::int64 (proof.mOffsetFrames));
        result->setProperty ("input_frames", juce::int64 (proof.inputFrames));
        result->setProperty ("b_max", proof.bMax);
        juce::Array<juce::var> lags, scores;
        for (unsigned ch = 0; ch < proof.channels && ch < 2; ++ch)
        {
            lags.add (proof.lag[ch]);
            scores.add (proof.normalizedPeak[ch]);
        }
        result->setProperty ("pilot_lag_samples", juce::var (lags));
        result->setProperty ("pilot_normalized_peak", juce::var (scores));
        juce::String digest;
        constexpr char hex[] = "0123456789abcdef";
        for (const auto byte : proof.programDigest)
            digest << juce::String::charToString (hex[byte >> 4]) << juce::String::charToString (hex[byte & 15]);
        result->setProperty ("program_digest", digest);
        data->setProperty ("pdc_judge_observation", juce::var (result));
    }
    data->setProperty ("status", verdict == 2 ? "series captured, review required"
        : verdict == 1 ? "take captured" : "incomplete or interrupted");
    if (! storage::writeText (directory.getChildFile ("evidence.json"),
            hypha::json_text::toString (request), false, false, "\n")) verdict = 0;
    return verdict;
}

void Controller::collectReport()
{
    if (! pending.valid() || pending.wait_for (std::chrono::seconds (0)) != std::future_status::ready) return;
    auto result = pending.get();
    const auto verdict = result.generation == revision.load() ? result.verdict : 0;
    if (verdict == 1) session = std::move (result.session);
    if (verdict) ++stage;
    if (verdict != 1) session.reset();
    if (! verdict) stage = 0;
    message = verdict == 2 ? "U07Q | 3 repeats saved. Review required"
            : verdict == 1 ? "U07Q | Saved. Prepare next"
            : "U07Q | Incomplete. Check evidence";
}
}

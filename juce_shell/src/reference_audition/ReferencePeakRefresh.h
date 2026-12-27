#pragma once
#include "ReferenceExactPcmReader.h"
#include "ReferencePinnedSource.h"
#include "kirin_hypha_reference_visual_ffi.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
inline bool requiresPeakRefresh (const RuntimeSource& source) noexcept
{
    return estimatedLossyFile(juce::File(source.absolutePath))
        || (source.audio.sampleRateHz >= 96000 && source.measurementSummary.has_value());
}
inline bool hasPeakRefresh (const RuntimeSource& source, const RuntimeCue& cue) noexcept
{
    return !requiresPeakRefresh (source) || (source.peakRefreshReady
        && source.peakRefreshCueRate == cue.sampleRateHz && source.peakRefreshCueStart == cue.startSample
        && source.peakRefreshCueEnd == cue.endSample);
}

// Only called from source verification's async worker, after source identity
// has been verified. Same pinned reader, no audio callback, no saved file write.
inline juce::String refreshReferencePeak (std::shared_ptr<RuntimeSource> source,
                                          const RuntimeCue& cue,
                                          const RuntimeV2SourceRepository& repository)
{
    if (hasPeakRefresh (*source, cue)) return {};
    revision_detail::PinnedSource pinned (source);
    if (!pinned.sameIdentity()) return "reference_source_revalidating";
    const bool lossy = estimatedLossyFile(juce::File(source->absolutePath));
    const auto actual = pinned.openedSnapshot()->actualDecodedFrames();
    if (lossy && !actual) return "reference_source_decode_failed";
    if (actual) {
        source->decodedSampleFrames = *actual;
        source->decodedForSha256 = source->sourceFileSha256;
    }
    const bool remeasure = actual && std::abs(*actual - source->audio.totalSampleFrames) > 1152;
    // Keep the previously published numbers for a normal estimate and the
    // original high-rate refresh behavior; only larger differences change I.
    // 96 kHz and above keep the True Peak refresh that they had before.
    const bool highRatePeak = source->audio.sampleRateHz >= 96000 && source->measurementSummary.has_value();
    if (lossy && !remeasure && !highRatePeak) {
        RuntimeFileRevision revision;
        if (!pinned.verified(repository,revision) || !pinned.readSucceeded())
            return "reference_source_revalidating";
        source->peakRefreshReady = true;
        source->peakRefreshCueRate = cue.sampleRateHz;
        source->peakRefreshCueStart = cue.startSample;
        source->peakRefreshCueEnd = cue.endSample;
        return {};
    }
    // A source without saved figures still plays; only its level cannot be matched.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = exactPcmReader (formats, pinned.input());
    if (!reader || reader->sampleRate != double (source->audio.sampleRateHz)
        || reader->numChannels != source->audio.channels || reader->lengthInSamples != source->audio.totalSampleFrames
        || (reader->numChannels != 1 && reader->numChannels != 2) || reader->lengthInSamples <= 0)
        return "reference_source_audio_mismatch";
    if (actual) reader->lengthInSamples = *actual;
    const auto rate = static_cast<std::uint32_t> (source->audio.sampleRateHz);
    const auto channels = static_cast<int> (source->audio.channels);
    using Meter = std::unique_ptr<KirinReferenceVisualMeter, decltype (&kirin_reference_visual_drop)>;
    Meter whole (kirin_reference_visual_capture_create (rate, channels), kirin_reference_visual_drop);
    const auto cueEnd = source->effectiveCueEnd(cue.endSample, cue.sampleRateHz);
    const bool validCue = cue.sampleRateHz == rate && cue.startSample >= 0 && cueEnd > cue.startSample;
    Meter cueMeter (validCue ? kirin_reference_visual_capture_create (rate, channels) : nullptr, kirin_reference_visual_drop);
    if (!whole || (validCue && !cueMeter)) return "reference_source_decode_failed";
    constexpr int block = 4096;
    juce::AudioBuffer<float> audio (channels, block);
    std::vector<float> pcm (static_cast<size_t> (channels * block));
    const auto push = [&](KirinReferenceVisualMeter* meter, int first, int count) {
        if (count <= 0) return true;
        KirinReferenceVisualBin bin {};
        return kirin_reference_visual_push (meter, pcm.data() + first * channels,
            static_cast<size_t> (count * channels)) && kirin_reference_visual_finish (meter, &bin);
    };
    for (std::int64_t at = 0; at < reader->lengthInSamples;)
    {
        if (pinned.invalidation()->load (std::memory_order_acquire) != 0) return "reference_source_revalidating";
        auto count = static_cast<int> (std::min<std::int64_t> (block, reader->lengthInSamples - at));
        if (!reader->read (&audio, 0, count, at, true, channels == 2) || !pinned.readSucceeded())
            return "reference_source_decode_failed";
        count = static_cast<int>(std::clamp<std::int64_t>(reader->lengthInSamples-at,0,count));
        if (reader->lengthInSamples != source->effectiveSampleFrames())
            return "reference_source_audio_mismatch"; // a different actual count requires fresh verification
        if (count == 0) break;
        for (int frame = 0; frame < count; ++frame)
            for (int ch = 0; ch < channels; ++ch)
            {
                auto value = audio.getSample (ch, frame);
                if (!std::isfinite (value)) return "reference_source_decode_failed";
                pcm[static_cast<size_t> (frame * channels + ch)] = value;
            }
        if (!push (whole.get(), 0, count)) return "reference_source_decode_failed";
        if (validCue)
        {
            const auto begin = std::max (at, cue.startSample);
            const auto end = std::min (at + count, cueEnd);
            if (begin < end && !push (cueMeter.get(), static_cast<int> (begin - at), static_cast<int> (end - begin)))
                return "reference_source_decode_failed";
        }
        at += count;
    }
    double integrated = 0.0, peak = 0.0, cuePeak = 0.0;
    if (!kirin_reference_visual_seal (whole.get(), &integrated, &peak)
        || !std::isfinite (peak) || peak < 0.0
        ) return "reference_source_decode_failed";
    const auto actualIntegrated = integrated;
    if (validCue && (!kirin_reference_visual_seal (cueMeter.get(), &integrated, &cuePeak)
            || !std::isfinite (cuePeak) || cuePeak < 0.0))
        return "reference_source_decode_failed";
    RuntimeFileRevision revision;
    if (!pinned.verified (repository, revision) || !pinned.readSucceeded())
        return "reference_source_revalidating";
    const auto db = [](double v) -> std::optional<double> {
        if (v <= 0.0) return {};
        return 20.0 * std::log10 (v);
    };
    if (auto& summary = source->measurementSummary) {
        if (remeasure) summary->loudnessLufsI = std::isfinite(actualIntegrated)
            && source->effectiveSampleFrames() >= static_cast<std::int64_t>(rate*0.4) ? std::optional<double>(actualIntegrated) : std::nullopt;
        summary->maximumTruePeakDbtp = db (peak);
    }
    source->peakRefreshCueIntegratedLufs = validCue && std::isfinite(integrated)
        && cueEnd-cue.startSample >= static_cast<std::int64_t>(rate*0.4) ? std::optional<double>(integrated) : std::nullopt;
    source->peakRefreshCueDbtp = validCue ? db (cuePeak) : std::nullopt;
    source->peakRefreshCueRate = cue.sampleRateHz;
    source->peakRefreshCueStart = cue.startSample;
    source->peakRefreshCueEnd = cue.endSample;
    source->peakRefreshReady = true;
    return {};
}
}

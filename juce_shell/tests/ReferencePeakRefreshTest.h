#pragma once
#include "../src/reference_audition/ReferencePeakRefresh.h"
#include "../src/reference_audition/ReferenceTrackingGain.h"
#include "../src/reference_audition/ReferenceTargetMeasurement.h"
namespace
{
void verifyReferencePeakRefresh (const juce::File& root)
{
    for (const int rate : {48000, 96000})
    {
        const auto work = root.getChildFile ("n1750-" + juce::String (rate));
        require (work.createDirectory().wasOk(), "disposable fixture directory");
        const auto file = work.getChildFile ("sine.wav");
        {
            auto stream = file.createOutputStream();
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (
                stream.release(), rate, 2, 24, {}, 0));
            require (writer != nullptr, "fixture writer");
            juce::AudioBuffer<float> audio (2, rate);
            const double amp = std::pow (10.0, -1.0/20.0);
            for (int i = 0; i < rate; ++i)
            {
                const double x = std::min (1.0, std::min (i, rate - 1 - i) / (rate * 0.01));
                const float value = static_cast<float> (amp * (1.0 - std::cos (juce::MathConstants<double>::pi * x)) / 2.0
                    * std::sin (juce::MathConstants<double>::pi * i/2.0 + 3.0*juce::MathConstants<double>::pi/8.0));
                audio.setSample (0, i, value); audio.setSample (1, i, value * .5f);
            }
            require (writer->writeFromAudioSampleBuffer (audio, 0, rate), "fixture samples");
        }
        const auto hash = juce::SHA256 (file).toHexString();
        const auto pcm = juce::String::repeatedString ("f", 64);
        auto registered = makeRuntimeV2Source (file, hash, pcm);
        auto* facts = registered["audio"].getDynamicObject();
        facts->setProperty ("sample_rate_hz", static_cast<juce::int64> (rate));
        facts->setProperty ("total_sample_frames", static_cast<juce::int64> (rate));
        const auto oldPeak = rate == 48000 ? -1.0 : -1.688;
        addRuntimeV2MeasurementSummary (registered, -12.0, oldPeak);
        ref::RuntimeCandidate candidate;
        candidate.candidateId = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
        candidate.sourceKind = "catalog_track";
        candidate.displayName = "N1750 isolated";
        candidate.sourceIdentityKey = "catalog:source-test:" + hash + ":" + pcm;
        candidate.sourceArtifact = stageRuntimeV2Artifact (root, "sources", registered);
        const ref::RuntimeCue cue {"bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb", "Full track", rate, 0, rate, false};
        ref::RuntimeV2SourceRepository repository (root);
        const auto loaded = repository.load (candidate);
        require (loaded.accepted() && repository.verifySourceFile (*loaded.source).isEmpty(), "actual receipt/PCM verification");
        auto privateState = std::make_shared<ref::RuntimeSource> (*loaded.source);
        require (ref::refreshReferencePeak (privateState, cue, repository).isEmpty(), "peak refresh worker helper");
        const double corrected = *privateState->measurementSummary->maximumTruePeakDbtp;
        const auto originalAgain = repository.load (candidate);
        require (originalAgain.accepted() && *originalAgain.source->measurementSummary->maximumTruePeakDbtp == oldPeak,
                 "registered source receipt unchanged");
        require (juce::SHA256 (file).toHexString() == hash, "original PCM unchanged");
        if (rate == 48000)
            require (!privateState->peakRefreshReady && corrected == oldPeak, "48 kHz zero refresh");
        else
        {
            require (privateState->peakRefreshReady && std::abs (corrected + 1.0) <= 0.2,
                     "96 kHz prior saved value replaced by independent truth");
            auto registration = makeRuntimeV2Source (file, hash, pcm);
            registration["audio"].getDynamicObject()->setProperty ("sample_rate_hz", static_cast<juce::int64> (rate));
            registration["audio"].getDynamicObject()->setProperty ("total_sample_frames", static_cast<juce::int64> (rate));
            const auto newlyMeasured = ref::measureTargetFile (file, [] { return false; });
            require (newlyMeasured.issue.isEmpty() && newlyMeasured.target.valid(), "new file measurement path");
            require (std::abs (newlyMeasured.target.maximumTruePeak - corrected) <= 1e-8,
                     "old receipt refresh matches a freshly measured file");
            addRuntimeV2MeasurementSummary (registration, -12.0, newlyMeasured.target.maximumTruePeak);
            auto nextCandidate = candidate;
            nextCandidate.sourceArtifact = stageRuntimeV2Artifact (root, "sources", registration);
            const auto fresh = repository.load (nextCandidate);
            require (fresh.accepted(), "fresh receipt");
            const double newPeak = *fresh.source->measurementSummary->maximumTruePeakDbtp;
            // The registered value goes through JSON, so the last bit of a double may differ
            // (measured: 2e-16 dB). The decision must be the same and the amount equal to 1e-12 dB.
            const double fromRefresh = ref::referencePeakShortfallDb (1.0, corrected, -1.0, 0.0);
            const double fromReceipt = ref::referencePeakShortfallDb (1.0, newPeak, -1.0, 0.0);
            require ((fromRefresh > 0.0) == (fromReceipt > 0.0) && std::abs (fromRefresh - fromReceipt) <= 1e-12,
                     "identical ceiling decision");
            require (privateState->peakRefreshCueDbtp && std::abs (*privateState->peakRefreshCueDbtp - corrected) < 1e-8,
                     "whole cue peak matches complete decoder");
            require (ref::hasPeakRefresh (*privateState, cue), "same cue is already refreshed");
        }
    }
}
}

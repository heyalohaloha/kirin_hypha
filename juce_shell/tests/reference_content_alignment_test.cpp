#include "reference_runtime_test_support.h"
#include "reference_runtime_test_entries.h"
#include "reference_rt_probe.h"
#include "../src/reference_audition/ReferenceContentAlignment.h"
#include "../src/reference_audition/ReferenceContentCorrelation.h"
#include "../src/reference_audition/ReferenceProbeAudio.h"
#include "../src/reference_audition/ReferenceRuntimeV2Blind.h"
#include "../src/reference_audition/ReferenceAudioPages.h"

void testReferenceContentAlignment (const juce::File& sandbox)
{
    testReferenceMonoVersion (sandbox);
    const auto unicode = juce::JSON::parse (juce::String::fromUTF8 (R"({"name":"低音","literal":"\\u4f4e","line":"\n","value":-0.0})"));
    require (ref::RuntimeEventTransport::canonicalJson (unicode) == juce::String::fromUTF8 (
        R"({"line":"\n","literal":"\\u4f4e","name":"低音","value":0})"), "Japanese labels and literal escapes must have the same canonical bytes in C++ and Kirin OS");
    require (ref::RuntimeEventTransport::canonicalJson (juce::var (0.5)).isEmpty(), "event canonicalization rejects values outside its integer measurement schema");
    constexpr int rate = 16000, channels = 2, frames = rate * 60, delay = 317;
    std::vector<float> original (static_cast<size_t> (frames));
    std::uint32_t noise = 913, envelope = 867;
    float amplitude = 0.1f, filtered = 0.0f;
    for (int frame = 0; frame < frames; ++frame)
    {
        if (frame % 1600 == 0) {
            envelope = envelope * 1664525u + 1013904223u;
            amplitude = 0.03f + static_cast<float> (envelope >> 8) / 16777216.0f * 0.25f;
        }
        noise = noise * 1664525u + 1013904223u;
        const auto value = static_cast<float> (noise >> 8) / 16777216.0f - 0.5f;
        filtered += 0.7f * (value - filtered);
        original[static_cast<size_t> (frame)] = filtered * amplitude;
    }
    juce::AudioBuffer<float> buffer (channels, frames + delay);
    buffer.clear();
    for (int frame = 0; frame < frames; ++frame)
    {
        buffer.setSample (0, frame + delay, original[static_cast<size_t> (frame)]);
        buffer.setSample (1, frame + delay, -original[static_cast<size_t> (frame)]);
    }
    const auto file = sandbox.getChildFile ("content-song.wav");
    {
        auto output = file.createOutputStream();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (output.release(), rate, channels, 32, {}, 0));
        require (writer && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()), "content source must be written");
    }
    ref::RuntimeSource source;
    source.sourceKind = "work_version";
    source.absolutePath = file.getFullPathName();
    source.sourceFileSha256 = juce::SHA256 (file).toHexString();
    require (ref::RuntimeV2SourceRepository (sandbox).readSourceRevision (source, source.revision), "alignment fixture has an actual source revision");
    std::vector<float> wholePcm (static_cast<size_t> (buffer.getNumSamples() * channels));
    for (int frame = 0; frame < buffer.getNumSamples(); ++frame)
        for (int channel = 0; channel < channels; ++channel)
            wholePcm[static_cast<size_t> (frame * channels + channel)] = buffer.getSample (channel, frame);
    source.sourcePcmSha256 = ref::referenceProbePcmHash (wholePcm);
    source.measurementSummary.emplace();
    source.measurementSummary->maximumTruePeakDbtp = -6.0; // Conservative fixture ceiling.
    source.audio = { rate, channels, frames + delay };
    ref::RuntimeDetailedMeasurement measured;
    measured.sourceFileSha256 = source.sourceFileSha256;
    measured.sourcePcmSha256 = source.sourcePcmSha256;
    measured.audio = source.audio;
    measured.waveform.emplace();
    measured.waveform->framesPerBin = rate / 10;
    measured.waveform->rmsMillidbfs.resize (channels);
    for (int first = 0; first < buffer.getNumSamples(); first += rate / 10)
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto count = juce::jmin (rate / 10, buffer.getNumSamples() - first);
            double energy = 0.0;
            for (int i = 0; i < count; ++i) {
                const auto value = buffer.getSample (channel, first + i);
                energy += static_cast<double> (value) * value;
            }
            measured.waveform->rmsMillidbfs[static_cast<size_t> (channel)].push_back (
                static_cast<std::int64_t> (std::llround (10000.0 * std::log10 (juce::jmax (1.0e-30, energy / count)))));
        }
    constexpr int sourceStart = 17 * rate + 613;
    ref::RuntimeACaptureAudio a;
    a.sampleRateHz = rate; a.channels = channels; a.startSample = rate * 8;
    a.frameCount = rate * 4;
    a.interleaved.resize (static_cast<size_t> (a.frameCount * channels));
    for (std::int64_t frame = 0; frame < a.frameCount; ++frame)
        for (int channel = 0; channel < channels; ++channel)
            a.interleaved[static_cast<size_t> (frame * channels + channel)] =
                std::tanh (original[static_cast<size_t> (sourceStart + frame)] * 1.5f) * (channel == 0 ? 1.0f : -1.0f);
    a.dawRevisionId = "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb";
    a.cuePcmSha256 = ref::referenceProbePcmHash (a.interleaved);
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto match = ref::alignReferenceContent (a, source, measured, false);
    std::cout << "content alignment " << match.established << " offset " << match.sourceStartSample
              << " expected " << sourceStart + delay << " score " << match.minimumCorrelation
              << " ambiguity " << match.minimumAmbiguityDb << " ms "
              << juce::Time::getMillisecondCounterHiRes() - started << '\n';
    require (match.established && std::abs (match.sourceStartSample - sourceStart - delay) <= 1,
             "OS measured RMS must locate nonlinear live A independently of DAW time without cancelling stereo anti-phase");
    require (match.alignedProbe.size() == a.interleaved.size(), "matched observation must retain complete calibrated sample bounds");
    ref::RuntimeV2Blind blind;
    require (blind.prepareWholeSong (a, source, match) && blind.snapshot().wholeSong,
             "verified content must prepare a whole-song comparison");
    // This fixture prepares each region synchronously before probing the RT render.
    ref::AudioPages pages { ref::AudioPages::ServiceMode::manual };
    require (pages.open (source, rate, channels, false).isEmpty(), "streamed source must open");
    require (blind.start(), "whole-song comparison must start without replacing live A");
    constexpr int callbackFrames = 257;
    juce::AudioBuffer<float> live (channels, callbackFrames);
    const auto beyondProbe = match.sourceStartSample + rate * 10;
    for (int stimulus = 1; stimulus <= 2; ++stimulus)
    {
        if (stimulus == 2) require (blind.requestStimulus (2), "second stimulus must be selectable");
        for (int callback = 0; callback < 200; ++callback)
        {
            const auto sourcePosition = beyondProbe + callback * callbackFrames;
            pages.request (sourcePosition); pages.service();
            for (int channel = 0; channel < channels; ++channel)
                for (int frame = 0; frame < callbackFrames; ++frame) live.setSample (channel, frame, 0.12345f);
            beginReferenceRtProbe();
            const bool rendered = blind.render (live, a.startSample + rate * 10 + callback * callbackFrames,
                                                true, &pages, sourcePosition);
            const auto heapOperations = endReferenceRtProbe();
            require (rendered && heapOperations == 0, "whole-song streaming and switches must perform zero C++ heap operations on the callback");
        }
    }
    require (blind.answer (1) && blind.reveal(), "two heard stimuli must allow answer and reveal");
    const auto revealed = blind.snapshot();
    const int aStimulus = revealed.revealedStimulusOneSide == 0 ? 1 : 2;
    const int bStimulus = aStimulus == 1 ? 2 : 1;
    require (blind.requestStimulus (bStimulus), "whole-song B can enter a preparation wait");
    pages.close();
    require (pages.open (source, rate, channels, false).isEmpty(), "streamed source can reopen with an empty cache");
    for (int channel = 0; channel < channels; ++channel)
        for (int frame = 0; frame < callbackFrames; ++frame) live.setSample (channel, frame, 0.23456f);
    require (blind.render (live, a.startSample + rate * 10, true, &pages, beyondProbe),
             "an empty page cache safely keeps live A without invalidating Blind");
    const auto waiting = blind.snapshot();
    require (waiting.phase == ref::BlindPhase::revealed && waiting.activeStimulus == 0
        && waiting.pendingStimulus == bStimulus,
        "the requested anonymous source remains pending until its page is ready");
    const auto safeAGain = static_cast<float> (std::pow (10.0, waiting.aGainDb / 20.0));
    const auto expectedSafeA = 0.23456f * safeAGain;
    require (std::memcmp (live.getReadPointer (0), &expectedSafeA, sizeof (float)) == 0,
             "page preparation never substitutes unverified B for live A");
    pages.request (beyondProbe); pages.service();
    require (blind.render (live, a.startSample + rate * 10, true, &pages, beyondProbe)
        && blind.snapshot().activeStimulus == bStimulus,
        "the same request becomes audible after its exact page is ready");
    require (blind.requestStimulus (aStimulus), "live A must remain selectable");
    pages.request (beyondProbe); pages.service();
    for (int callback = 0; callback < 3; ++callback)
    {
        for (int channel = 0; channel < channels; ++channel)
            for (int frame = 0; frame < callbackFrames; ++frame) live.setSample (channel, frame, 0.23456f);
        require (blind.render (live, a.startSample + rate * 10, true, &pages, beyondProbe), "live A must render");
    }
    const float expectedLive = 0.23456f;
    require (std::memcmp (live.getReadPointer (0) + callbackFrames - 1, &expectedLive, sizeof (float)) == 0,
             "A must be the unchanged current DAW sample, never the frozen observation");
    require (blind.requestStimulus (bStimulus), "whole-song B remains selectable at boundaries");
    const auto endPosition = pages.lengthInSamples() - 100;
    pages.request (endPosition); pages.service();
    require (blind.render (live, a.startSample, true, &pages, endPosition), "a callback may cross the source end safely");
    require (std::memcmp (live.getReadPointer (0) + callbackFrames - 1, &expectedLive, sizeof (float)) == 0,
             "samples beyond the source end must remain live A");
    const auto beforeOutside = blind.snapshot();
    for (int channel = 0; channel < channels; ++channel)
        for (int frame = 0; frame < callbackFrames; ++frame) live.setSample (channel, frame, expectedLive);
    require (blind.render (live, a.startSample, true, &pages, pages.lengthInSamples() + rate), "outside-song transport preserves A");
    const auto outside = blind.snapshot();
    require (outside.activeStimulus == 0 && outside.stimulusOneAudibleFrames == beforeOutside.stimulusOneAudibleFrames
        && outside.stimulusTwoAudibleFrames == beforeOutside.stimulusTwoAudibleFrames, "unheard out-of-range B must not produce audible receipts");
    require (!blind.render (live, 0, false, &pages, 0), "missing clock never produces Reference audio");
    require (std::memcmp (live.getReadPointer (0), &expectedLive, sizeof (float)) == 0, "failed clock leaves A bit identical");
    blind.end();
    require (! blind.renderInvalidatedA (live, false, false) && ! blind.completeNormalReturn(),
             "offline or bypass cannot confirm Blind END");
    require (blind.renderInvalidatedA (live, true, false) && blind.completeNormalReturn()
        && std::memcmp (live.getReadPointer (0), &expectedLive, sizeof (float)) == 0,
        "explicit END must pass the original A even without a timeline");

    // A stopped host may leave its last playing flag set and send no more calls.
    using namespace std::chrono_literals;
    ref::RuntimeV2Blind stalled;
    require (stalled.prepareWholeSong (a, source, match), "prepare stalled Blind");
    std::atomic<std::uint64_t> heartbeat { 91 };
    const ref::RuntimeV2Blind::ReturnClock::time_point origin {};
    pages.request (beyondProbe); pages.service();
    for (std::uint64_t token : { 11u, 12u, 13u })
    {
        const auto start = origin + std::chrono::seconds (10 * token);
        require (stalled.startSession (false, token, token)
            && stalled.render (live, a.startSample, true, &pages, beyondProbe), "hear Blind before stopping");
        stalled.serviceStoppedReturn (false, heartbeat, start);
        require (!stalled.completeNormalReturn(), "no return without END");
        stalled.end();
        stalled.serviceStoppedReturn (true, heartbeat, start);
        require (!stalled.completeNormalReturn(), "a different trial cannot inherit an elapsed deadline");
        if (token != 13)
        {
            ++heartbeat;
            stalled.serviceStoppedReturn (true, heartbeat, start + 2s);
            stalled.serviceStoppedReturn (true, heartbeat, start + 3999ms);
            require (!stalled.completeNormalReturn(), "a callback restarts the quiet interval");
            stalled.serviceStoppedReturn (true, heartbeat, start + 4s);
        }
        else stalled.serviceStoppedReturn (false, heartbeat, start);
        ref::ReferenceSessionRetirement retired;
        require (stalled.retirableOutputGateToken() == token && stalled.completeNormalReturn (retired)
            && retired.outputGateToken == token, "only the ended Blind releases its gate");
    }
    pages.close();
    auto silence = a;
    std::fill (silence.interleaved.begin(), silence.interleaved.end(), 0.0f);
    const auto silenceMatch = ref::alignReferenceContent (silence, source, measured, false, match.sourceStartSample);
    require (!silenceMatch.established && silenceMatch.reason != "reference_alignment_content_changed",
             "silence cannot invent or contradict a previously accepted song map");
    auto unrelated = a;
    for (auto& value : unrelated.interleaved) {
        noise = noise * 1664525u + 1013904223u;
        value = static_cast<float> (noise >> 8) / 16777216.0f - 0.5f;
    }
    require (ref::alignReferenceContent (unrelated, source, measured, false, match.sourceStartSample).reason
        == "reference_alignment_content_changed", "three incompatible informative probes detect a changed A source");
    require (ref::alignReferenceContent (unrelated, source, measured, false).reason
        == "reference_alignment_no_match",
        "an informative A with no verified Version match must not report indefinite alignment");
    require (ref::alignReferenceContent (silence, source, measured, false).reason
        != "reference_alignment_no_match",
        "silence cannot establish that the selected Version does not match");
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    std::vector<float> invalidProbe;
    require (reader && !ref::readReferenceProbe (*reader, -1, 1024, rate * 2, channels, invalidProbe)
        && !ref::readReferenceProbe (*reader, reader->lengthInSamples - 10, 1024, rate * 2, channels, invalidProbe),
        "sample-rate conversion must reject missing source bounds rather than extrapolate a probe");
    auto resampled = a;
    resampled.sampleRateHz = 48000; resampled.startSample = 8 * 48000; resampled.frameCount = 4 * 48000;
    require (ref::readReferenceProbe (*reader, sourceStart + delay, resampled.frameCount, 48000, channels,
        resampled.interleaved), "approved source conversion must prepare a bounded observation");
    require (!ref::alignReferenceContent (resampled, source, measured, false).established,
        "different sample rates require explicit conversion approval");
    const auto converted = ref::alignReferenceContent (resampled, source, measured, true);
    require (converted.established && std::abs (converted.sourceStartSample - sourceStart - delay) <= 1,
        "approved conversion must preserve the measured source sample position");
    auto changed = measured;
    changed.sourceFileSha256 = juce::String::repeatedString ("f", 64);
    require (!ref::alignReferenceContent (a, source, changed, false).established, "stale measured source must be rejected");
    ref::RuntimeACaptureAudio timelineMastered;
    timelineMastered.sampleRateHz = rate;
    timelineMastered.channels = channels;
    timelineMastered.startSample = 8 * rate;
    timelineMastered.frameCount = rate * 4;
    timelineMastered.interleaved.resize (
        static_cast<size_t> (timelineMastered.frameCount * channels));
    std::array<std::array<float, 7>, channels> allPassInput {}, allPassOutput {};
    const std::array<float, 7> allPassCoefficients {
        0.98f, -0.96f, 0.94f, -0.92f, 0.9f, -0.88f, 0.86f,
    };
    for (std::int64_t frame = 0; frame < timelineMastered.frameCount; ++frame)
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto value = buffer.getSample (
                channel, static_cast<int> (timelineMastered.startSample + frame));
            auto shifted = value;
            for (size_t stage = 0; stage < allPassCoefficients.size(); ++stage)
            {
                const auto coefficient = channel == 0
                    ? allPassCoefficients[stage] : -allPassCoefficients[stage];
                const auto input = shifted;
                shifted = -coefficient * input
                    + allPassInput[static_cast<size_t> (channel)][stage]
                    + coefficient * allPassOutput[static_cast<size_t> (channel)][stage];
                allPassInput[static_cast<size_t> (channel)][stage] = input;
                allPassOutput[static_cast<size_t> (channel)][stage] = shifted;
            }
            timelineMastered.interleaved[static_cast<size_t> (frame * channels + channel)]
                = std::tanh (shifted * 2.2f) * 0.45f;
        }
    timelineMastered.cuePcmSha256 = ref::referenceProbePcmHash (
        timelineMastered.interleaved);
    std::vector<float> timelineOriginal (timelineMastered.interleaved.size());
    for (std::int64_t frame = 0; frame < timelineMastered.frameCount; ++frame)
        for (int channel = 0; channel < channels; ++channel)
            timelineOriginal[static_cast<size_t> (frame * channels + channel)]
                = buffer.getSample (channel, static_cast<int> (timelineMastered.startSample + frame));
    const auto timelineIdentity = ref::correlateReferenceEnvelope (
        timelineMastered.interleaved, timelineOriginal, rate, channels);
    std::cout << "mastered timeline envelope fast=" << timelineIdentity.fastCorrelation
              << " slow=" << timelineIdentity.slowCorrelation
              << " onset=" << timelineIdentity.onsetCorrelation
              << " bands=" << timelineIdentity.bandMedianCorrelation
              << " agreeing=" << timelineIdentity.agreeingBands << '\n';
    require (timelineIdentity.accepted,
             "mastered timeline fixture must retain a robust envelope identity");
    const auto masteredTimeline = ref::alignReferenceContent (
        timelineMastered, source, measured, false);
    std::cout << "mastered timeline established=" << masteredTimeline.established
              << " source=" << masteredTimeline.sourceStartSample
              << " score=" << masteredTimeline.minimumCorrelation
              << " reason=" << masteredTimeline.reason << '\n';
    require (masteredTimeline.established
                 && masteredTimeline.sourceStartSample == timelineMastered.startSample,
             "same-Work mastering changes must use a content-confirmed exact host timeline");
    constexpr int displacedSourceStart = 23 * rate + 31;
    auto displacedMastered = timelineMastered;
    displacedMastered.startSample = 8 * rate;
    allPassInput = {};
    allPassOutput = {};
    for (std::int64_t frame = 0; frame < displacedMastered.frameCount; ++frame)
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto value = buffer.getSample (
                channel, displacedSourceStart + static_cast<int> (frame));
            auto shifted = value;
            for (size_t stage = 0; stage < allPassCoefficients.size(); ++stage)
            {
                const auto coefficient = channel == 0
                    ? allPassCoefficients[stage] : -allPassCoefficients[stage];
                const auto input = shifted;
                shifted = -coefficient * input
                    + allPassInput[static_cast<size_t> (channel)][stage]
                    + coefficient * allPassOutput[static_cast<size_t> (channel)][stage];
                allPassInput[static_cast<size_t> (channel)][stage] = input;
                allPassOutput[static_cast<size_t> (channel)][stage] = shifted;
            }
            displacedMastered.interleaved[static_cast<size_t> (frame * channels + channel)]
                = std::tanh (shifted * 2.2f) * 0.45f;
        }
    displacedMastered.cuePcmSha256 = ref::referenceProbePcmHash (
        displacedMastered.interleaved);
    const auto masteredDisplaced = ref::alignReferenceContent (
        displacedMastered, source, measured, false);
    std::cout << "mastered displaced established=" << masteredDisplaced.established
              << " source=" << masteredDisplaced.sourceStartSample
              << " expected=" << displacedSourceStart
              << " score=" << masteredDisplaced.minimumCorrelation
              << " ambiguity=" << masteredDisplaced.minimumAmbiguityDb
              << " reason=" << masteredDisplaced.reason << '\n';
    require (masteredDisplaced.established
                 && std::abs (masteredDisplaced.sourceStartSample - displacedSourceStart) <= 2,
             "same-Work mastering changes must locate content when DAW and source timelines differ");
    const auto masteredDisplacedCached = ref::alignReferenceContent (
        displacedMastered, source, measured, false, masteredDisplaced.sourceStartSample);
    require (masteredDisplacedCached.established
                 && masteredDisplacedCached.sourceStartSample == masteredDisplaced.sourceStartSample,
             "a verified mastered source map must remain stable on the next observation");
    require (file.deleteFile(), "source removal must succeed");
    require (ref::alignReferenceContent (a, source, measured, false).established, "a private verified source remains usable across a temporary path loss");
    // Two identical choruses at different song positions cannot be disambiguated
    // by choosing the first one or trusting the DAW time hint.
    reader.reset();
    for (int channel = 0; channel < channels; ++channel)
        buffer.copyFrom (channel, 30 * rate, buffer, channel, 0, 30 * rate);
    for (auto& rms : measured.waveform->rmsMillidbfs)
        std::copy_n (rms.begin(), 300, rms.begin() + 300);
    {
        auto output = file.createOutputStream();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (output.release(), rate, channels, 32, {}, 0));
        require (writer && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()), "repeated source fixture must be written");
    }
    source.sourceFileSha256 = measured.sourceFileSha256 = juce::SHA256 (file).toHexString();
    require (ref::RuntimeV2SourceRepository (sandbox).readSourceRevision (source, source.revision), "replacement alignment fixture has its own revision");
    for (int frame = 0; frame < buffer.getNumSamples(); ++frame)
        for (int channel = 0; channel < channels; ++channel)
            wholePcm[static_cast<size_t> (frame * channels + channel)] = buffer.getSample (channel, frame);
    source.sourcePcmSha256 = measured.sourcePcmSha256 = ref::referenceProbePcmHash (wholePcm);
    const auto repeated = ref::alignReferenceContent (a, source, measured, false);
    require (!repeated.established && repeated.reason == "reference_alignment_ambiguous",
        "identical repeated passages must wait for distinguishing content");
    testReferenceRealContentAlignment();
}

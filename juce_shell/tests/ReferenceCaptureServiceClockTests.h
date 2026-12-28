#pragma once
#include "TestTemporaryDirectory.h"
#include "TestPathBudget.h"
#include "reference_runtime_test_support.h"

namespace
{
void verifyCaptureServiceClockContract()
{
    const auto root = hypha::tests::temporaryParent().getChildFile (
        "capture-service-clock-" + juce::Uuid().toString().substring (0, 12)); // several test programs run this side by side
    require (root.createDirectory(), "capture service clock fixture exists");
    const ref::RuntimeIdentity identity { "service-clock-runtime", workId, 42 };
    constexpr std::int64_t issued = 1'000'000;
    const juce::String recording = "55555555-5555-4555-8555-555555555555";
    ref::RuntimeABindingRepository repository (root);
    require (writeJson (repository.bindingFile (identity.runtimeInstanceId),
        makeRuntimeABinding (identity, recording, issued, issued + 9'000)), "a valid fixed-time authority is published");
    const auto binding = repository.load (identity, issued);
    require (binding.has_value(), "the service test uses an actually parsed valid binding");
    {
        ref::RuntimeACapture capture (root);
        std::int64_t position = 0;
        juce::AudioBuffer<float> input (2, 8'000);
        for (int channel = 0; channel < 2; ++channel)
            for (int frame = 0; frame < input.getNumSamples(); ++frame) input.setSample (channel, frame, 0.125f);
        const auto observeCapture = [&] (std::int64_t now) {
            capture.service (binding, 8'000, 2, now);
            if (now == issued + 1)
            {
                juce::AudioBuffer<float> large (2, 32000);
                for (int i = 0; i < 32000; ++i)
                {
                    large.setSample (0, i, float (i + 8192) / 65536.0f);
                    large.setSample (1, i, -float (i + 8192) / 65536.0f);
                }
                capture.observe (large, position, true, true, true);
                position += large.getNumSamples();
            }
            else for (int block = 0; block < 4; ++block)
            {
                capture.observe (input, position, true, true, true);
                position += input.getNumSamples();
            }
            capture.service (binding, 8'000, 2, now);
        };
        observeCapture (issued);
        const auto first = capture.currentAudio();
        require (first && first->frameCount == 32'000 && capture.captureFile (identity.runtimeInstanceId).existsAsFile(),
                 "normal authority captures and publishes the actual queued PCM");
        capture.service (binding, 8'000, 2, issued - 1);
        require (! capture.currentAudio() && ! capture.currentReceipt()
            && ! capture.captureFile (identity.runtimeInstanceId).exists(),
            "a backwards service clock rejects the cached future-issued authority and clears its PCM and receipt");
        observeCapture (issued + 1);
        require (capture.currentAudio() && capture.currentAudio() != first,
                 "normal time recovers using new actual PCM after rejected authority");
        const auto recovered = capture.currentAudio();
        require (recovered->interleaved.size() == 64000, "large callback covers the complete capture");
        for (int i = 0; i < 32000; ++i)
            require (recovered->interleaved[2 * i] == float (i + 8192) / 65536.0f
                     && recovered->interleaved[2 * i + 1] == -float (i + 8192) / 65536.0f,
                     "A capture retains both channels across every slot boundary");
        // Change both rate and layout. At 8192 Hz one full four-second window
        // is exactly the largest supported host block, split across four slots.
        const auto serviceMono = [&] { capture.service (binding, 8192, 1, issued + 2); };
        serviceMono();
        require (! capture.currentAudio() && ! capture.currentReceipt(), "format change retires stereo capture");
        juce::AudioBuffer<float> mono (1, 32769);
        for (int i = 0; i < mono.getNumSamples(); ++i) mono.setSample (0, i, float (1 + i) / 65536.0f);
        auto push = [&] (int frames, std::int64_t start) {
            juce::AudioBuffer<float> block (mono.getArrayOfWritePointers(), 1, frames);
            capture.observe (block, start, true, true, true);
        };
        push (32769, 0);
        serviceMono();
        require (! capture.currentAudio(), "oversize callback cannot publish a truncated result");
        for (int n = 0; n < 28; ++n) push (1, n);
        push (32768, 28); // only three slots free
        serviceMono();
        require (! capture.currentAudio() && ! capture.currentReceipt(), "full queue retires the entire window");
        push (32768, 40000); // reuse slots after the write index wrapped
        serviceMono();
        const auto full = capture.currentAudio();
        require (full && full->interleaved.size() == 32768, "full-size mono window recovers after queue pressure");
        for (int i = 0; i < 32768; ++i)
            require (full->interleaved[i] == mono.getSample (0, i), "mono slots preserve every sample");
        push (0, 72768);
        serviceMono();
        require (capture.currentAudio() == full, "empty callback does not retire the window");
        push (1, 72769);
        serviceMono();
        require (! capture.currentAudio() && ! capture.currentReceipt(), "one missing frame invalidates continuity");
        capture.service (binding, 8'000, 2, issued + 9'001);
        require (! capture.currentAudio() && ! capture.currentReceipt(), "expired authority clears captured PCM without extending its lease");
        observeCapture (issued - 1);
        require (! capture.currentAudio() && ! capture.currentReceipt(), "future authority cannot arm or consume a new observation");
        capture.service (binding, 8'000, 2, issued + 9'000);
        require (hypha::tests::reference_control::captureEnabledFor (capture, {}), "the exact inclusive authority expiry remains accepted");
        capture.service (std::nullopt, 8'000, 2, issued);
        require (! hypha::tests::reference_control::captureEnabledFor (capture, {}), "missing authority remains fail closed");
    }
    require (hypha::tests::removeFixtureDirectory (root), "capture service fixtures are removed after destruction");
    std::cout << "A capture service clock: current, backwards, future, expired, boundary and real PCM recovery PASS\n";
}
}

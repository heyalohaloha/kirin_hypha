#include "AutomaticPairGuardFixture.h"
#include "AutomaticPairManyFixture.h"
#include "AuditFreqRestoreOpenEditorTest.h"

int main (int argc, char** argv)
{
    if (argc != 2) return 2;
    ReferenceValidationStorageSandbox sandbox;
    if (std::string (argv[1]) == "record")
    {
       #if JUCE_WINDOWS
        const auto identity = sandbox.directory().getChildFile ("home/AppData/Roaming/Kirin OS/identity.json");
       #else
        const auto identity = sandbox.directory().getChildFile ("home/Library/Application Support/Kirin OS/identity.json");
       #endif
        if (! identity.isAChildOf (sandbox.directory()) || identity.getParentDirectory().createDirectory().failed()
            || ! identity.appendText (R"({"schema_version":"1.0","installation_id":"test-install","hardware_id":"test-hardware","hardware_components":{"iop":"a","sn":"b","bd":"c"},"machine_signature":"test-signature","license":"os","created_at":"2026-01-01T00:00:00Z","last_verified_at":"2026-01-01T00:00:00Z"})")) return 2;
    }
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
   #if JUCE_MAC
    initialiseBlindProductHostApplication();
   #endif
    juce::ScopedJuceInitialiser_GUI init;
    hypha::tests::editor_product::ScopedChainTimingStorage chainTimingStorage (sandbox.directory());
    if (std::string (argv[1]) == "metric-try-read-format-lock")
    {
        // A stale UI poll must return while a different thread still owns the
        // same lock a sample-rate/host format change takes in prepareToPlay.
        Processor processor (Processor::Role::Post);
        std::promise<void> owned, unblock;
        auto allow = unblock.get_future();
        auto ready = owned.get_future();
        std::thread writer ([&]
        {
            const juce::ScopedLock lock (processor.*fixturePlaying (hypha::tests::FormatHandleLock {}));
            owned.set_value();
            allow.wait();
        });
        ready.wait();
        auto reading = std::async (std::launch::async, [&]
        {
            KirinReferenceLiveMetricFrame frame {};
            std::uint64_t pairRevision {};
            return processor.pollReferenceLiveMetrics (frame, pairRevision);
        });
        const bool immediate = reading.wait_for (std::chrono::seconds (2)) == std::future_status::ready;
        unblock.set_value();
        writer.join();
        const auto status = reading.get();
        if (! immediate || status != hypha::metric_needle::ReadStatus::busy)
        {
            std::cerr << "PSR/CREST reader blocked on or borrowed a changing format\n";
            return 1;
        }
        // The message-thread scope lookup must not fall back to a blocking
        // lock after a failed format read. Keep the writer until both calls return.
        std::promise<void> changing, returned;
        auto done = returned.get_future();
        auto changed = changing.get_future();
        auto owner = std::async (std::launch::async, [&]
        {
            const juce::ScopedLock lock (processor.*fixturePlaying (hypha::tests::FormatHandleLock {}));
            changing.set_value();
            return done.wait_for (std::chrono::seconds (2)) == std::future_status::ready;
        });
        changed.wait();
        processor.serviceReferenceMetrics();
        const auto value = processor.sharedMetricZero (hypha::metric_needle::Face::psr, true);
        returned.set_value();
        if (! owner.get() || value.generation || value.rate)
        {
            std::cerr << "Reference metric scope blocked on or reused a changing format\n";
            return 1;
        }
        return 0;
    }
    if (std::string (argv[1]) == "headless-watch-context-restore")
    {
        const auto root = sandbox.directory().getChildFile ("tmp/kirin");
        using Context = hypha::meter_context::MeterContext;
        for (const auto mode : { Context::trackStem, Context::twoMix })
        {
            juce::MemoryBlock state;
            {
                Processor saving (Processor::Role::Post);
                saving.setMeterContextPreference (mode, false);
                saving.getStateInformation (state);
            }
            Processor restored (Processor::Role::Post);
            restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            hypha::tests::prepareFixtureProcessor (restored, 48'000, 512);
            (restored.*fixturePlaying (hypha::tests::EnableHeadlessWrites {})) ();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (30);
            bool found = false;
            while (std::chrono::steady_clock::now() < deadline && ! found)
            {
                for (const auto& path : root.findChildFiles (juce::File::findFiles, true, "post.json"))
                {
                    if (! path.isAChildOf (root) || path.isSymbolicLink()) return 2;
                    const auto wire = juce::JSON::parse (path.loadFileAsString());
                    if (wire["instance_id"].toString() == restored.instanceId() && restored.instanceId().isNotEmpty())
                    {
                        const auto expected = mode == Context::trackStem ? "track" : "2mix";
                        found = wire["context"]["measurement"].toString() == expected;
                        if (wire["context"].isObject() && ! found)
                        {
                            std::cerr << "headless Watch restore published the wrong context\n";
                            return 1;
                        }
                    }
                }
                // Poll publication every 100 ms within the eight-second deadline.
                if (! found) juce::Thread::sleep (100);
            }
            if (! found) { std::cerr << "headless Watch restore produced no matching context\n"; return 1; }
        }
        return 0;
    }
    if (std::string (argv[1]) == "restore-without-host-dirty")
    {
        struct DirtyListener final : juce::AudioProcessorListener
        {
            int count = 0;
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
            {
                if (details.nonParameterStateChanged) ++count;
            }
        };
        Processor restored (Processor::Role::Post);
        juce::XmlElement xml ("KirinHyphaState");
        xml.setAttribute ("display_state_version", 5);
        xml.setAttribute ("observatory_width", 3600);
        xml.setAttribute ("observatory_height", 2400);
        juce::MemoryBlock state; juce::AudioProcessor::copyXmlToBinary (xml, state);
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        DirtyListener listener;
        restored.addListener (&listener);
        std::unique_ptr<juce::AudioProcessorEditor> editor (restored.createEditorIfNeeded());
        if (! editor || editor->getWidth() >= 3600)
        {
            restored.removeListener (&listener);
            std::cerr << "invalid restore fixture: no display-constrained editor\n";
            return 2;
        }
        editor.reset();  // Closing flushes the same host dirty event as waiting for the size timer.
        restored.removeListener (&listener);
        if (listener.count != 0)
        {
            std::cerr << "read-only project reopen marked the host dirty: " << listener.count << '\n';
            return 1;
        }
        const auto present = hypha::observatory::unpackEditorSize (restored.observatoryEditorSizePreference());
        if (present.width != 3600 || present.height != 2400)
        {
            std::cerr << "read-only project reopen changed the stored size\n";
            return 1;
        }
        return 0;
    }
    if (std::string (argv[1]) == "freq-mono-transition")
    {
        const auto format = [] (Processor& p, juce::AudioChannelSet channels)
        {
            auto layout = p.getBusesLayout();
            layout.inputBuses.set (0, channels);
            layout.outputBuses.set (0, channels);
            if (!p.setBusesLayout (layout)) return false;
            // Match the host lifecycle: direct fixture prepare does not set JUCE's rate metadata.
            p.setRateAndBufferSizeDetails (48000.0, 512);
            hypha::tests::prepareFixtureProcessor (p, 48000, 512);
            return p.getSampleRate() == 48000.0
                && p.getTotalNumInputChannels() == channels.size();
        };
        Processor current (Processor::Role::Post);
        const auto select = [] (Processor& p)
        {
            return p.setSpectrumDisplaySelection (KIRIN_SPECTRUM_CHANNEL_MID, true)
                && p.setSpectrumDisplaySelection (KIRIN_SPECTRUM_SELECTION_MID_SIDE, true)
                && p.spectrumSingleChannelMode() == KIRIN_SPECTRUM_CHANNEL_MID;
        };
        if (!format (current, juce::AudioChannelSet::stereo()) || !select (current)) return 2;
        const auto analysisOwner = current.beginAnalysisUiSession();
        const hypha::analysis::Demand stereoDemand { hypha::analysis::Kind::midSideSpectrum, 0u, 1u };
        const hypha::analysis::Demand fallbackDemand { hypha::analysis::Kind::spectrum, KIRIN_SPECTRUM_CHANNEL_LR, 1u };
        if (!current.setAnalysisDemand (analysisOwner, stereoDemand)
            || current.requestedAnalysisDemand() != stereoDemand) return 2;
        juce::MemoryBlock bytes;
        current.getStateInformation (bytes);
        if (!format (current, juce::AudioChannelSet::mono())) return 2;
        const bool monoDemand = current.requestedAnalysisDemand() == fallbackDemand;
        if (!format (current, juce::AudioChannelSet::stereo())) return 2;
        const bool stereoDemandRestored = current.requestedAnalysisDemand() == fallbackDemand;
        current.endAnalysisUiSession (analysisOwner);
        Processor restoredMono (Processor::Role::Post);
        if (!format (restoredMono, juce::AudioChannelSet::mono())) return 2;
        restoredMono.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
        if (!format (restoredMono, juce::AudioChannelSet::stereo())) return 2;
        const auto aligned = [] (const Processor& p)
        {
            return p.spectrumDisplaySelection() == KIRIN_SPECTRUM_CHANNEL_LR
                && p.spectrumSingleChannelMode() == KIRIN_SPECTRUM_CHANNEL_LR;
        };
        const bool monoTransition = aligned (current);
        const bool monoRestore = aligned (restoredMono);
        std::cerr << "mono transition LR=" << monoTransition << "; mono checkpoint LR=" << monoRestore << std::endl;
        std::cerr << "mono requested LR=" << monoDemand
                  << "; returned stereo requested LR=" << stereoDemandRestored << std::endl;
        return monoTransition && monoRestore && monoDemand && stereoDemandRestored ? 0 : 1;
    }
    if (std::string (argv[1]) == "freq-project-state")
    {
        const auto stereo = [] (Processor& processor)
        {
            auto layout = processor.getBusesLayout();
            layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
            layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
            return processor.setBusesLayout (layout);
        };
        const auto checkRoundTrip = [&] (uint8_t selection, const char* label)
        {
            juce::MemoryBlock state;
            {
                Processor source (Processor::Role::Post);
                if (! stereo (source) || ! source.setSpectrumDisplaySelection (selection, true)
                    || source.spectrumDisplaySelection() != selection)
                {
                    std::cerr << "invalid FREQ state fixture before save: " << label << '\n';
                    return false;
                }
                source.getStateInformation (state);
            }
            Processor reopened (Processor::Role::Post);
            reopened.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
            if (! stereo (reopened)) return false;
            hypha::tests::prepareFixtureProcessor (reopened, 48'000, 512);
            if (reopened.spectrumDisplaySelection() != selection)
            {
                std::cerr << "FREQ project restore lost " << label << "; restored selection="
                          << static_cast<int> (reopened.spectrumDisplaySelection()) << '\n';
                return false;
            }
            return true;
        };
        const bool midSide = checkRoundTrip (KIRIN_SPECTRUM_SELECTION_MID_SIDE, "M/S");
        const bool side = checkRoundTrip (KIRIN_SPECTRUM_CHANNEL_SIDE, "Side");
        juce::XmlElement legacy ("KirinHyphaState");
        juce::MemoryBlock oldState;
        juce::AudioProcessor::copyXmlToBinary (legacy, oldState);
        Processor reopened (Processor::Role::Post);
        reopened.setStateInformation (oldState.getData(), static_cast<int> (oldState.getSize()));
        const bool legacyLr = reopened.spectrumDisplaySelection() == KIRIN_SPECTRUM_CHANNEL_LR;
        if (! legacyLr) std::cerr << "FREQ legacy project state must restore LR\n";
        const auto rejectsUnavailable = [] (const char* stored, bool delta, bool mono)
        {
            Processor reopened (Processor::Role::Post);
            if (mono)
            {
                auto layout = reopened.getBusesLayout();
                layout.inputBuses.set (0, juce::AudioChannelSet::mono());
                layout.outputBuses.set (0, juce::AudioChannelSet::mono());
                if (! reopened.setBusesLayout (layout)) return false;
            }
            juce::XmlElement invalid ("KirinHyphaState");
            invalid.setAttribute ("display_state_version", 5);
            invalid.setAttribute ("observatory_target", delta ? 1 : 0);
            invalid.setAttribute ("freq_display_selection", stored);
            invalid.setAttribute ("freq_single_channel", stored);
            juce::MemoryBlock bytes; juce::AudioProcessor::copyXmlToBinary (invalid, bytes);
            reopened.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
            hypha::tests::prepareFixtureProcessor (reopened, 48'000, 512);
            if (reopened.spectrumDisplaySelection() != KIRIN_SPECTRUM_CHANNEL_LR
                || reopened.spectrumSingleChannelMode() != KIRIN_SPECTRUM_CHANNEL_LR)
            {
                std::cerr << "FREQ project restore did not fall back to LR: " << stored << '\n';
                return false;
            }
            return true;
        };
        return midSide && side && legacyLr && rejectsUnavailable ("invalid", false, false)
            && rejectsUnavailable ("3", true, false)
            && rejectsUnavailable ("2", false, true)
            && hypha::tests::audit_freq_restore::verify() ? 0 : 1;
    }
    if (std::string (argv[1]) == "late")
    {
        Processor fresh (Processor::Role::Post);
        juce::MemoryBlock state; fresh.getStateInformation (state);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        if (! xml || xml->getStringAttribute ("instance_id").isNotEmpty()) return 2;
        fresh.setStateInformation (state.getData(), (int) state.getSize());
        if (fresh.instanceId().isNotEmpty()) return 2;
        std::cout << "PASS: before enable, round-trip identity is empty" << std::endl;
    }
    const auto mode = std::string (argv[1]);
    if (mode.rfind ("many-", 0) == 0)
    {
        const auto ordinal = std::stoi (mode.substr (5));
        if (ordinal < 33 || ordinal > 40) return 2;
        ManyPairTest test (ordinal);
        juce::MessageManager::getInstance()->runDispatchLoop();
        return test.passed ? 0 : 1;
    }
    GuardTest test (argv[1]);
    juce::MessageManager::getInstance()->runDispatchLoop();
    return test.passed ? 0 : 1;
}

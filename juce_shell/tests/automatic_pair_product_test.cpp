#include "AutomaticPairFixtureDeadline.h"
#include "../src/PluginProcessor.h"
#include "../src/HyphaFeedbackStrip.h"
#include "../src/HyphaPairLabels.h"
#include "TestProcessorStorage.h"
#include "AutomaticPairOffscreenEditor.h"
#include "ReferenceValidationStorageSandbox.h"
#include "EditorProductChecks.h"
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <cstring>

namespace
{
// Exact 1,947-entry history, with 200 stale PRE records and no live owner.
[[maybe_unused]] void seedPairHistory (const juce::File& sandbox)
{
    const auto root = sandbox.getChildFile ("tmp/kirin");
    const auto history = root.getChildFile ("cap-history");
    if (sandbox.isSymbolicLink() || root.isSymbolicLink() || history.exists()
        || !history.isAChildOf (sandbox) || history.createDirectory().failed())
        throw std::runtime_error ("pair test requires a private history fixture");
    for (int i = 0; i < 200; ++i)
    {
        const auto id = "cap-stale-" + juce::String (i);
        const auto instance = history.getChildFile (id);
        const auto file = instance.getChildFile ("pre.json");
        auto owner = juce::String ("00000000-0000-4000-8000-")
            + juce::String::toHexString (i + 1).paddedLeft ('0', 12);
        auto json = "{\"instance_id\":\"" + id + "\",\"watch_owner_id\":\"" + owner
            + "\",\"host_process_id\":1,\"signal_state\":\"inactive\"}";
        if (instance.createDirectory().failed() || file.exists())
            throw std::runtime_error ("could not create private PRE fixture");
        {
            juce::FileOutputStream writer (file);
            if (!writer.openedOk() || !writer.writeText (json, false, false, "\n"))
                throw std::runtime_error ("could not write private PRE fixture");
            writer.flush();
            if (writer.getStatus().failed())
                throw std::runtime_error ("could not flush private PRE fixture");
        }
        if (!file.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (7)))
            throw std::runtime_error ("could not seed stale PRE");
    }
    // D01: keep all 200 stale PREs and exactly 1,947 entries. Turn 301
    // unrelated leaves into empty instance directories: the five commit
    // scans must not spend the 2,048 JSON opens on missing PRE/POST files.
    constexpr int shelves = 501;
    for (int i = 200; i < shelves; ++i)
        if (history.getChildFile ("cap-empty-" + juce::String (i)).createDirectory().failed())
            throw std::runtime_error ("could not seed sparse candidate history");
    for (int i = 0; i < 1947 - 1 - 200 - shelves; ++i)
        if (root.getChildFile ("cap-unused-" + juce::String (i)).create().failed())
            throw std::runtime_error ("could not seed historical entry");
    std::cout << "D01 fixture: " << shelves << " shelves, 200 stale PRE, 1947 entries" << std::endl;
}

class AutomaticPairTest : private juce::Timer
{
public:
    AutomaticPairTest()
    {
        for (auto role : { KirinHyphaProcessorBase::Role::Pre, KirinHyphaProcessorBase::Role::Post })
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
            auto processor = std::make_unique<KirinHyphaProcessorBase> (role);
            if (role == KirinHyphaProcessorBase::Role::Post)
            {
                juce::MemoryBlock state;
                processor->getStateInformation (state);
                const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                if (! xml || xml->getStringAttribute ("instance_id").isNotEmpty())
                    throw std::runtime_error ("fresh POST must have an empty instance ID");
                processor->setStateInformation (state.getData(), (int) state.getSize());
            }
            hypha::tests::prepareFixtureProcessor (*processor, 48000, 512);
            (role == KirinHyphaProcessorBase::Role::Pre ? pre : post) = std::move (processor);
        }
        startTimer (50);
    }
    ~AutomaticPairTest() override { stopTimer(); editor.reset(); pre->releaseResources(); post->releaseResources(); }
    bool passed = false;
private:
    void finish (const char* reason)
    {
        std::cout << reason << std::endl;
        stopTimer();
        juce::MessageManager::getInstance()->stopDispatchLoop();
    }
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (recording);
            info.setIsRecording (recording);
            info.setTimeInSamples (0);
            return info;
        }
        bool recording = true;
    } host;

    void setRecording (bool recording)
    {
        host.recording = recording;
        post->setPlayHead (&host);
        juce::AudioBuffer<float> audio (2, 512);
        audio.clear();
        juce::MidiBuffer midi;
        post->processBlock (audio, midi);
        post->setPlayHead (nullptr);
    }
    bool showsCandidate (juce::Component& component) const
    {
        if (auto* name = dynamic_cast<hypha::EditableName*> (&component))
            if (name->isShowing() && (name->showsSelectionPreview (expectedBadge)
                || name->showsSelectionPreview (hypha::pair_labels::candidateShort))) return true;
        for (auto* child : component.getChildren())
            if (showsCandidate (*child)) return true;
        return false;
    }

    void timerCallback() override
    {
        const auto elapsed = std::chrono::steady_clock::now() - start;
        if (elapsed > std::chrono::seconds (35)) return finish ("FAIL: fixture did not produce a single PRE");
        if (! hypha::tests::fixtureStorageReady (*pre) || ! hypha::tests::fixtureStorageReady (*post)) return;
        if (! seen && ! preview) preview = post->createPairPreview();
        // A scan may take up to its 2 s limit; asking again sooner cancels it on a busy machine.
        if (! seen && (! demanded || std::chrono::steady_clock::now() - requested > std::chrono::milliseconds (2100))
            && hypha::pair_preview::request (preview))
        { demanded = true; requested = std::chrono::steady_clock::now(); }
        KirinPairPreviewValue value {};
        if (! seen && preview && kirin_hypha_pair_preview_poll (preview.get(), &value)
            && value.complete && value.has_single)
        {
            expectedBadge = hypha::pair_labels::candidateLabel (
                juce::String::fromUTF8 (value.candidate.name), juce::String::fromUTF8 (value.candidate.instance_id));
            seen = true;
            found = std::chrono::steady_clock::now();
            std::cout << "fixture: exactly one available PRE; editor closed" << std::endl;
        }
        if (! seen) return;
        preview.reset();
        if (! editor)
        {
            if (post->pairedPreInstanceId() == pre->instanceId())
                return finish ("FAIL: paired while editor is closed");
            if (std::chrono::steady_clock::now() - found < std::chrono::seconds (4)) return;
            setRecording (true);
            if (! post->isHostRecording() || post->automaticPairNeedsService())
                return finish ("FAIL: recording did not inhibit pairing");
            editor.reset (makeAutomaticPairEditor (*post));
            editor->addToDesktop (0);
           #if defined (KIRIN_HYPHA_AUTO_PAIR_CONTENTION_FIXTURE)
            kirin_hypha_test_arm_auto_pair_contention();
           #endif
            editor->setVisible (true);
            found = std::chrono::steady_clock::now();
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (stage == 0 && hypha::test_pair_deadline::expired(released, now, found, releasedAt))
        {
            std::cout << "D01: recording badge seen=" << badgeSeen << ", released=" << released
                      << ", elapsed ms=" << std::chrono::duration_cast<std::chrono::milliseconds> (now - found).count()
                      << std::endl;
            if (released)
                std::cout << "D01: eligible elapsed ms="
                          << std::chrono::duration_cast<std::chrono::milliseconds> (now - releasedAt).count()
                          << ", paired at deadline read=" << (post->pairedPreInstanceId() == pre->instanceId()) << std::endl;
            reportAutomaticPairRefusal();
            return finish ("FAIL: known single PRE not paired within 5s of eligible release (or recording setup timed out)");
        }
        if (! released)
        {
            if (! post->isHostRecording() || post->automaticPairNeedsService()
                || post->pairedPreInstanceId().isNotEmpty())
                return finish ("FAIL: paired while host was recording");
           #if defined (KIRIN_HYPHA_AUTO_PAIR_CONTENTION_FIXTURE)
            if (kirin_hypha_test_auto_pair_contention_state() != 1)
                return finish ("FAIL: selection attempted during recording");
           #endif
            if (! badgeSeen)
            {
                if (! showsCandidate (*editor)) return;
                badgeSeen = true;
                badgeAt = now;
                std::cout << "D01: single PRE badge during host recording" << std::endl;
            }
            if (now - badgeAt < std::chrono::milliseconds (500)) return;
            setRecording (false);
            if (post->isHostRecording() || ! post->automaticPairNeedsService())
                return finish ("FAIL: host recording did not release pairing");
            released = true;
            releasedAt = now;
            return;
        }
       #if defined (KIRIN_HYPHA_AUTO_PAIR_CONTENTION_FIXTURE)
        const auto contention = kirin_hypha_test_auto_pair_contention_state();
        if (contention == 3) return finish ("FAIL: fixture did not observe lock contention");
        if (contention == 2 && ! contentionObserved)
        {
            if (post->pairedPreInstanceId().isNotEmpty())
                return finish ("FAIL: an unknown owner was selected");
            contentionObserved = true;
            contentionAt = std::chrono::steady_clock::now();
        }
        if (post->pairedPreInstanceId() == pre->instanceId())
        {
            if (! contentionObserved || std::chrono::steady_clock::now() - contentionAt >= std::chrono::seconds (7))
                return finish ("FAIL: no fresh selection inside the short retry window");
            std::cout << "D01: badge to pair ms=" << std::chrono::duration_cast<std::chrono::milliseconds> (now - badgeAt).count()
                      << ", eligible to conflict ms=" << std::chrono::duration_cast<std::chrono::milliseconds> (contentionAt - releasedAt).count()
                      << ", conflict to pair ms=" << std::chrono::duration_cast<std::chrono::milliseconds> (now - contentionAt).count()
                      << std::endl;
            passed = true;
            return finish ("PASS: real editor paired after one scoped ownership conflict");
        }
        if (contentionObserved && std::chrono::steady_clock::now() - contentionAt >= std::chrono::seconds (7))
            return finish ("FAIL: no fresh selection inside the short retry window");
       #endif
        if (stage == 1)
        {
            if (post->pairedPreInstanceId().isNotEmpty()) return;
            juce::MemoryBlock saved;
            post->getStateInformation (saved);
            const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
            if (! xml || ! xml->getBoolAttribute ("pair_explicitly_disconnected", false))
                return finish ("FAIL: unpair intent not saved");
            editor.reset();
            post->releaseResources(); post.reset();
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
            post = std::make_unique<KirinHyphaProcessorBase> (KirinHyphaProcessorBase::Role::Post);
            post->setStateInformation (saved.getData(), (int) saved.getSize());
            hypha::tests::prepareFixtureProcessor (*post, 48000, 512);
            editor.reset (makeAutomaticPairEditor (*post)); editor->addToDesktop (0); editor->setVisible (true);
            found = std::chrono::steady_clock::now(); stage = 2;
            return;
        }
        if (stage == 2)
        {
            if (post->pairedPreInstanceId().isNotEmpty() || post->automaticPairNeedsService())
                return finish ("FAIL: unpaired POST reconnected");
            if (std::chrono::steady_clock::now() - found < std::chrono::seconds (5)) return;
            const auto foreignId = post->instanceId();
            if (foreignId.isEmpty()) return finish ("FAIL: foreign instance ID missing");
            editor.reset(); post->releaseResources(); post.reset();
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
            post = std::make_unique<KirinHyphaProcessorBase> (KirinHyphaProcessorBase::Role::Post);
            juce::MemoryBlock state; post->getStateInformation (state);
            auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
            if (! xml) return finish ("FAIL: foreign state fixture");
            xml->setAttribute ("instance_id", foreignId);
            juce::AudioProcessor::copyXmlToBinary (*xml, state);
            post->setStateInformation (state.getData(), (int) state.getSize());
            hypha::tests::prepareFixtureProcessor (*post, 48000, 512);
            editor.reset (makeAutomaticPairEditor (*post)); editor->addToDesktop (0); editor->setVisible (true);
            found = std::chrono::steady_clock::now(); stage = 3; return;
        }
        if (stage == 3)
        {
            if (post->pairedPreInstanceId().isNotEmpty() || post->automaticPairNeedsService())
                return finish ("FAIL: foreign state paired automatically");
            if (std::chrono::steady_clock::now() - found < std::chrono::seconds (5)) return;
            passed = true;
            return finish ("PASS: self round trip, persistent unpair, foreign state");
        }
        if (post->pairedPreInstanceId() == pre->instanceId())
        {
            std::cout << "D01: visible editor to paired ms="
                      << std::chrono::duration_cast<std::chrono::milliseconds> (now - found).count()
                      << ", badge to pair ms=" << std::chrono::duration_cast<std::chrono::milliseconds> (now - badgeAt).count()
                      << ", eligible to pair ms=" << std::chrono::duration_cast<std::chrono::milliseconds> (now - releasedAt).count()
                      << std::endl;
            auto findFeedback = [] (auto&& self, juce::Component& parent) -> hypha::FeedbackStrip*
            {
                if (auto* strip = dynamic_cast<hypha::FeedbackStrip*> (&parent)) return strip;
                for (auto* child : parent.getChildren())
                    if (auto* result = self (self, *child)) return result;
                return nullptr;
            };
            const auto* strip = findFeedback (findFeedback, *editor);
            if (! strip || ! strip->isVisible() || ! strip->text().startsWith ("Paired with PRE"))
                return finish ("FAIL: automatic pairing notice missing");
            const auto outputStates = post->outputStates();
            std::cout << "pair output states: " << outputStates << ", record: " << post->isRecording()
                      << ", latency: " << post->getLatencySamples()
                      << ", live: " << post->liveCompareStatus().active << std::endl;
            // The ordinary exact-selection path revokes old authority and briefly reports
            // cleanup pending; it does not start or own an audible comparison.
            const auto cleanup = hypha::output_owner::bit (hypha::output_owner::State::liveRestoring);
            if (post->isRecording() || post->getLatencySamples() != 0 || post->liveCompareStatus().active
                || (outputStates & ~cleanup) != 0)
                return finish ("FAIL: automatic pair started record or listening");
            juce::AudioBuffer<float> audio (2, 512), original (2, 512);
            for (int channel = 0; channel < 2; ++channel)
            {
                for (int sample = 0; sample < 512; ++sample)
                    audio.setSample (channel, sample, (sample - 256) * 0.001f);
                original.copyFrom (channel, 0, audio, channel, 0, 512);
            }
            juce::MidiBuffer midi;
            post->processBlock (audio, midi);
            for (int channel = 0; channel < 2; ++channel)
                if (std::memcmp (audio.getReadPointer (channel), original.getReadPointer (channel),
                                 512 * sizeof (float)) != 0)
                    return finish ("FAIL: automatic pair changed A audio");
            const bool noticeTranslated = hypha::i18n::translate (strip->text(), hypha::i18n::Language::japanese) != strip->text();
            const bool actionTranslated = hypha::i18n::translate ("Unpair", hypha::i18n::Language::japanese) != "Unpair";
            std::cout << "notice translation: " << noticeTranslated << ", action translation: " << actionTranslated << std::endl;
            if (! noticeTranslated || ! actionTranslated) return finish ("FAIL: pairing notice translation missing");
            auto* button = dynamic_cast<juce::TextButton*> (strip->findChildWithID ("feedback-unpair"));
            if (! button || ! button->isVisible() || button->getWidth() < 40 || button->getHeight() < 12)
                return finish ("FAIL: unpair button missing or too small");
            button->triggerClick(); stage = 1; found = std::chrono::steady_clock::now();
            return;
        }
    }
    // Diagnostic only, after the five-second verdict above has already failed. Replays the
    // two lists the automatic commit reads, inside the product's own unchanged commit budget,
    // so the log tells an exhausted budget from a PRE that another POST owns.
    void reportAutomaticPairRefusal()
    {
        using clock = std::chrono::steady_clock;
        const auto millis = [] (clock::duration d) { return std::chrono::duration_cast<std::chrono::milliseconds> (d).count(); };
        const bool needsService = post->automaticPairNeedsService();
        const auto began = clock::now();
        const bool budget = kirin_hypha_auto_pair_commit_begin();
        const auto candidates = post->enumeratePreCandidates();
        const auto afterCandidates = clock::now();
        const bool candidatesInBudget = budget && kirin_hypha_auto_pair_commit_allowed();
        const auto claims = post->enumeratePostPairClaims();
        const auto afterClaims = clock::now();
        const bool claimsInBudget = budget && kirin_hypha_auto_pair_commit_allowed();
        if (budget) kirin_hypha_auto_pair_commit_end();
        const auto ownId = post->instanceId();
        const auto preId = pre->instanceId();
        int available = 0;
        bool preListed = false, preOwnedByOther = false;
        for (const auto& candidate : candidates)
        {
            bool owned = false;
            for (const auto& claim : claims)
                if (claim.instanceId != ownId
                    && ((claim.hasPairedPreInstanceId && claim.pairedPreInstanceId == candidate.instanceId)
                        || (! claim.hasPairedPreInstanceId && claim.hasPairPreName && candidate.hasName
                            && candidate.name.isNotEmpty() && claim.pairPreName == candidate.name)))
                    owned = true;
            if (! owned) ++available;
            if (candidate.instanceId == preId) { preListed = true; preOwnedByOther = owned; }
        }
        std::cout << "diagnostic: automatic pair still needed=" << needsService
                  << ", commit budget opened=" << budget
                  << ", PRE list: " << candidates.size() << " in " << millis (afterCandidates - began)
                  << " ms, inside budget=" << candidatesInBudget
                  << ", POST claims: " << claims.size() << " in " << millis (afterClaims - afterCandidates)
                  << " ms, inside budget=" << claimsInBudget
                  << ", available PRE=" << available << ", fixture PRE listed=" << preListed
                  << ", fixture PRE owned by another POST=" << preOwnedByOther
                  << ", paired PRE empty=" << post->pairedPreInstanceId().isEmpty() << std::endl;
        std::cout << "diagnostic: "
                  << (! candidatesInBudget || ! claimsInBudget ? "the commit scan ran out of its budget"
                      : preOwnedByOther ? "the fixture PRE is owned by another POST"
                      : available != 1 || ! preListed ? "the commit scan did not see exactly the fixture PRE"
                      : "the commit scan was complete and the PRE was free; the refusal came later")
                  << std::endl;
    }
    std::unique_ptr<KirinHyphaProcessorBase> pre, post;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    hypha::pair_preview::Ticket preview;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now(), found, requested;
    bool demanded = false, seen = false;
    juce::String expectedBadge;
    bool badgeSeen = false, released = false;
    std::chrono::steady_clock::time_point badgeAt, releasedAt;
   #if defined (KIRIN_HYPHA_AUTO_PAIR_CONTENTION_FIXTURE)
    bool contentionObserved = false;
    std::chrono::steady_clock::time_point contentionAt;
   #endif
    int stage = 0;
};
}

int main()
{
    ReferenceValidationStorageSandbox sandbox;
   #if ! defined (KIRIN_HYPHA_AUTO_PAIR_CONTENTION_FIXTURE)
    seedPairHistory (sandbox.directory());
   #endif
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
   #if JUCE_MAC
    initialiseBlindProductHostApplication();
   #endif
    juce::ScopedJuceInitialiser_GUI init;
    hypha::tests::editor_product::ScopedChainTimingStorage chainTimingStorage (sandbox.directory());
    AutomaticPairTest test;
    juce::MessageManager::getInstance()->runDispatchLoop();
    return test.passed ? 0 : 1;
}

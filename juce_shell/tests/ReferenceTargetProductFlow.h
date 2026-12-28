#pragma once
#include "../src/HyphaReferenceComponent.h"
#include "../src/HyphaObservatoryContract.h"
#include "../src/HyphaReferenceCueSummary.h"
#include "../src/HyphaReferenceBalance.h"
#include "../src/HyphaReferenceOverlay.h"
#include "../src/HyphaReferenceStatusModel.h"
#include "../src/PluginEditor.h"
#include <algorithm>
#include <chrono>

namespace hypha::tests::target_editor
{
struct HoldTag {};
void holdTimeline (KirinHyphaEditor&, std::shared_ptr<const reference_audition::VisualTimeline>, HoldTag);
void refresh (KirinHyphaEditor&, HoldTag);
template <auto Timeline, auto Deadline, auto Refresh> struct HoldAccess
{
    friend void holdTimeline (KirinHyphaEditor& editor, std::shared_ptr<const reference_audition::VisualTimeline> timeline, HoldTag)
    {
        editor.*Timeline = std::move (timeline);
        editor.*Deadline = juce::Time::getMillisecondCounterHiRes() + 3000;
    }
    friend void refresh (KirinHyphaEditor& editor, HoldTag) { (editor.*Refresh) ({}, false, -1); }
};
template struct HoldAccess<&KirinHyphaEditor::referenceSwitchTimeline, &KirinHyphaEditor::referenceSwitchHoldUntilMs,
                          &KirinHyphaEditor::refreshReferenceAudition>;
struct ServiceTag {};
void serviceProcessor (KirinHyphaProcessorBase&, ServiceTag);
template <auto Tick> struct ProcessorAccess
{
    friend void serviceProcessor (KirinHyphaProcessorBase& processor, ServiceTag) { (processor.*Tick)(); }
};
template struct ProcessorAccess<&KirinHyphaProcessorBase::timerCallback>;
}

// Runs inside the existing product fixture's event loop and real audio callback.
class ReferenceTargetProductFlow
{
public:
    bool advance (KirinHyphaProcessorBase& processor, const juce::File& input, const juce::File& root,
                  std::atomic<bool>& playing)
    {
        using Action = hypha::reference_audition::TargetRequest::Action;
        if (std::chrono::steady_clock::now() - started > std::chrono::seconds (30))
        {
            const auto runtime = processor.referenceAuditionSnapshot();
            std::cerr << "Target stage " << stage << " / license " << processor.licenseIsOs()
                << " / A frames " << (runtime.visualTimeline && runtime.visualTimeline->aKirin ? runtime.visualTimeline->aKirin->frames : 0)
                << " / Check " << runtime.checkReady << " / MATCH blocks " << processor.referenceWindowLoudness (2).neededBlocks
                << " / editor visible " << (editor && editor->isVisible());
            if (auto* panel = editor ? findPanel (*editor) : nullptr)
            {
                const auto& shown = panel->state();
                std::cerr << " / panel slot " << shown.comparisonSlot
                    << " / panel A frames " << (shown.aKirin ? shown.aKirin->frames : 0);
                if (auto* bar = panel->findChildWithID ("reference-targets"))
                    if (auto* make = bar->findChildWithID ("reference-make-target"))
                        std::cerr << " / make visible " << make->isVisible() << " / enabled " << make->isEnabled();
            }
            std::cerr << '\n';
            require (false, "target product makes progress");
        }
        if (! editor)
        {
            processor.setObservatoryDomainPreference (static_cast<uint8_t> (hypha::observatory::Domain::reference));
            editor.reset (processor.createEditorIfNeeded());
            require (editor != nullptr, "target product creates the shipping editor");
            editor->setSize (900, 600);
            // The saved REFERENCE view authorizes media only on a real host surface.
            editor->addToDesktop (juce::ComponentPeer::windowIsTemporary);
            editor->setVisible (true);
            require (editor->getPeer() != nullptr && editor->isShowing(), "target product has a native Reference surface");
        }
        auto* panel = findPanel (*editor);
        if (! panel || ! panel->isVisible()) return false;
        const auto runtime = processor.referenceAuditionSnapshot();
        if (stage == 0)
        {
            require (! runtime.libraryReceived, "local target creation needs no Kirin OS publication");
            if (runtime.aWindowTarget.slot != 3)
            { processor.selectReferenceVisualSlot (3); return false; } // wait for the controller's initial state
            if (! windowChosen)
            {
                if (! processor.selectReferenceAWindow (runtime.aWindowTarget, hypha::reference_audition::AWindowChoice::seconds3)) return false;
                windowChosen = true;
            }
            if (! runtime.visualTimeline || ! runtime.visualTimeline->aKirin || runtime.visualTimeline->aKirin->frames < 30) return false;
            // This fixture already observed the actual producer threshold. Pull it through the
            // shipping refresh path on this GUI tick rather than waiting on two timers in phase.
            // The button still must enable through the real panel, never from a test setter.
            auto* shipping = dynamic_cast<KirinHyphaEditor*> (editor.get());
            require (shipping != nullptr, "initial target test uses the shipping editor");
            hypha::tests::target_editor::refresh (*shipping, {});
            auto* bar = panel->findChildWithID ("reference-targets");
            require (bar && bar->isVisible(), "licensed owner can reach target controls before registration");
            auto* details = dynamic_cast<juce::Button*> (bar->findChildWithID ("reference-target-details"));
            auto* make = dynamic_cast<juce::Button*> (bar->findChildWithID ("reference-make-target"));
            require (details && make, "target management controls exist");
            if (! make->isVisible()) details->onClick();
            if (! make->isEnabled()) return false;
            make->onClick();
            const auto targets = processor.referenceTargetSnapshot();
            require (targets.collection.items.size() == 1, "the real MAKE TARGET button stores A's window");
            // MAKE shows the new target in B's chart at once and leaves what plays unchanged (B-1955);
            // comparing it alone in ONE is the user's next press.
            selected = targets.collection.items.front().id;
            require (processor.changeReferenceTarget ({ hypha::reference_audition::TargetRequest::Action::select, {},
                                                        selected, targets.restoreEpoch }),
                     "the made target can be chosen for ONE");
            openedEpoch = targets.restoreEpoch;
            require (! processor.selectReferenceC(), "no unavailable C source starts audio");
            processor.getStateInformation (saved);
            const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
            require (xml && xml->getChildByName ("MeasuredTargets")
                && ! xml->getChildByName ("MeasuredTargets")->toString().contains (input.getFullPathName()),
                "the product's project state saves measurements without audio or source paths");
            juce::StringArray files;
            for (int i = 0; i < 20; ++i) files.add (input.getFullPathName());
            panel->filesDropped (files, 0, 0);
            stage = 1; started = std::chrono::steady_clock::now();
            return false;
        }
        if (stage == 1)
        {
            if (panel->state().comparisonSlot != 3 || panel->state().targets.collection.selected != selected) return false;
            require (! panel->state().targetSelected, "the target does not replace C's Check");
            if (! compactRequested)
            {
                auto* list = dynamic_cast<hypha::reference_ui::SongList*> (panel->findChildWithID ("reference-song-list"));
                if (! list || ! list->isVisible() || list->rows().empty()) return false;
                require (std::any_of (list->rows().begin(), list->rows().end(), [&] (const auto& row) {
                    return row.target && row.selected && row.id == selected;
                }), "MAKE TARGET selects the measured row in the real B list");
                const auto items = hypha::reference_ui::overlayItems (panel->state());
                require (std::any_of (items.begin(), items.end(), [&] (const auto& item) {
                    return item.id == selected && item.target && item.drawable();
                }), "the new B target can be drawn immediately");
                editor->setSize (300, 200); compactRequested = true; return false;
            }
            if (! expanded)
            {
                if (panel->state().blindLargeScreen) return false;
                auto* bar = panel->findChildWithID ("reference-targets");
                require (bar && bar->isVisible(), "B target management remains reachable at 100%");
                editor->setSize (900, 600); expanded = true; return false;
            }
            const auto targets = processor.referenceTargetSnapshot();
            require (targets.collection.selected == selected, "file measurement preserves the selected B target");
            if (targets.measuring) return false;
            require (targets.collection.items.size() == 16 && targets.waiting == 5 && targets.issue == "5 QUEUED / REMOVE A TARGET TO CONTINUE",
                     "the real REF drop fills the fifteen remaining slots and queues the five remaining files");
            auto legacyProject = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
            require (legacyProject && legacyProject->getChildByName ("ReferenceChoices"), "project contains Reference choices");
            legacyProject->getChildByName ("ReferenceChoices")->setAttribute ("viewed_slot", 2);
            juce::MemoryBlock legacyData; juce::AudioProcessor::copyXmlToBinary (*legacyProject, legacyData);
            processor.setStateInformation (legacyData.getData(), static_cast<int> (legacyData.getSize()));
            const auto round = processor.referenceTargetSnapshot();
            require (round.waiting == 0 && round.collection.items.size() == 1 && round.collection.selected == selected
                && ! processor.referenceAuditionSnapshot().bSelected, "processor state round trip retains facts and never starts playback");
            require (processor.selectReferenceVisualSlot (3), "the old C target remains available on B after restore");
            auto* shipping = dynamic_cast<KirinHyphaEditor*> (editor.get());
            require (shipping != nullptr, "the restored project uses the shipping editor");
            hypha::tests::target_editor::refresh (*shipping, {});
            auto* restoredList = dynamic_cast<hypha::reference_ui::SongList*> (panel->findChildWithID ("reference-song-list"));
            require (restoredList && restoredList->isVisible() && std::any_of (restoredList->rows().begin(), restoredList->rows().end(),
                [&] (const auto& row) { return row.target && row.selected && row.id == selected; }),
                "a target saved on C in an old project is selected in the real B list after opening");
            require (! processor.changeReferenceTarget ({ Action::select, {}, {}, openedEpoch })
                && processor.referenceTargetSnapshot().collection.selected == selected,
                "a stale menu reply cannot overwrite the processor's restored selection");
            require (processor.changeReferenceTarget ({ Action::importFiles, { input.getFullPathName() }, {} }), "product import starts again");
            require (processor.changeReferenceTarget ({ Action::cancel, {}, {} }), "product cancel action succeeds");
            require (! processor.referenceTargetSnapshot().measuring
                && processor.referenceTargetSnapshot().collection.items.size() == 1, "product cancellation keeps the prior target");
            juce::XmlElement old ("KirinHyphaState");
            juce::MemoryBlock oldData; juce::AudioProcessor::copyXmlToBinary (old, oldData);
            processor.setStateInformation (oldData.getData(), static_cast<int> (oldData.getSize()));
            require (processor.referenceTargetSnapshot().collection.items.empty(), "old project state clears only the new target collection");
            processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
            require (processor.changeReferenceTarget ({ Action::importFiles, { input.getFullPathName() }, {} }), "import overlaps legacy state restore");
            const juce::String legacy (R"({"version":"1.1.26","params":{},"fields":{"name":"\"Legacy\""}})");
            processor.setStateInformation (legacy.toRawUTF8(), static_cast<int> (legacy.getNumBytesAsUTF8()));
            const auto cleared = processor.referenceTargetSnapshot();
            require (cleared.collection.items.empty() && cleared.collection.selected.isEmpty() && ! cleared.measuring,
                     "accepted legacy JSON clears local targets, selection and the active import");
            processor.setObservatoryDomainPreference (static_cast<uint8_t> (hypha::observatory::Domain::reference));
            const auto shortFile = root.getChildFile ("short-target.wav");
            require (root.createDirectory().wasOk(), "short target fixture directory");
            juce::WavAudioFormat format;
            juce::AudioBuffer<float> shortAudio (1, 96000);
            for (int n = 0; n < shortAudio.getNumSamples(); ++n)
                shortAudio.setSample (0, n, 0.05f * static_cast<float> (std::sin (n * 0.13)));
            std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (shortFile.createOutputStream().release(), 48000, 1, 24, {}, 0));
            require (writer && writer->writeFromAudioSampleBuffer (shortAudio, 0, shortAudio.getNumSamples()), "short target fixture");
            writer.reset();
            require (processor.changeReferenceTarget ({ Action::importFiles, { shortFile.getFullPathName() }, {} }), "a short import follows the cancelled legacy generation");
            stage = 2; started = std::chrono::steady_clock::now(); return false;
        }
        if (stage == 2)
        {
            const auto targets = processor.referenceTargetSnapshot();
            if (targets.measuring) return false;
            require (targets.collection.items.size() == 1 && targets.collection.selected.isEmpty(),
                     "after both worker jobs settle only the post-restore import is published");
            if (! processor.selectReferenceAWindow (runtime.aWindowTarget, hypha::reference_audition::AWindowChoice::cue)) return false;
            selected = targets.collection.items.front().id;
            require (processor.changeReferenceTarget ({ Action::select, {}, selected }), "select the new numeric target");
            checkSourceReceipt = writeLongCheck (root);
            stage = 3; started = std::chrono::steady_clock::now(); return false;
        }
        if (stage == 3)
        {
            const auto& check = runtime.checkSelection ? *runtime.checkSelection : runtime;
            if (! presetChosen)
            {
                if (check.presets.empty() || ! processor.selectReferencePreset (check.presets.front().id)) return false;
                presetChosen = true; return false;
            }
            const auto match = processor.referenceWindowLoudness (2);
            if (check.state != hypha::reference_audition::RuntimeState::ready || ! check.auditionBuffered || match.neededBlocks != 300) return false;
            if (runtime.aWindowTarget.slot != 3)
            { processor.selectReferenceVisualSlot (3); return false; } // selecting a Check opens C; return to B
            if (processor.referenceTargetSnapshot().collection.selected != selected)
            { require (processor.changeReferenceTarget ({ Action::select, {}, selected }), "select B target after the long Check"); return false; }
            if (panel->state().comparisonSlot != 3 || panel->state().targets.collection.selected != selected) return false;
            const auto* selectedTarget = panel->state().targets.collection.find (selected);
            require (selectedTarget && selectedTarget->channels == 1, "real drop retains mono target metadata in B");
            const auto items = hypha::reference_ui::overlayItems (panel->state());
            require (! items.empty() && items.back().id == selected && items.back().drawable(),
                     "imported target immediately appears in B's drawable data");
            require (! panel->state().targetSelected, "the B target does not replace C");
            auto withoutTarget = panel->state(); withoutTarget.targets.collection.selected.clear();
            // An import turns ALL on (B-1955), so the target is drawn as an overlay line as well as in ONE.
            auto& overlayLines = withoutTarget.overlay.lines;
            overlayLines.erase (std::remove_if (overlayLines.begin(), overlayLines.end(),
                                                [&] (const auto& line) { return line.id == selected; }), overlayLines.end());
            juce::Image chart (juce::Image::ARGB, 400, 240, true), emptyChart (juce::Image::ARGB, 400, 240, true);
            juce::Graphics chartGraphics (chart), emptyGraphics (emptyChart);
            const auto context = hypha::presentation::forEditor (900, 600);
            hypha::reference_ui::paintReferenceBalance (chartGraphics, chart.getBounds().toFloat(), panel->state(), context);
            hypha::reference_ui::paintReferenceBalance (emptyGraphics, emptyChart.getBounds().toFloat(), withoutTarget, context);
            int different = 0;
            for (int y = 30; y < 210; ++y)
                for (int x = 15; x < 385; ++x)
                    different += chart.getPixelAt (x, y) != emptyChart.getPixelAt (x, y) ? 1 : 0;
            require (different > 20, "the imported B target changes the actual Balance chart immediately");
            if (! channelRoundTripped)
            {
                juce::MemoryBlock round;
                processor.getStateInformation (round);
                processor.setStateInformation (round.getData(), static_cast<int> (round.getSize()));
                require (processor.referenceTargetSnapshot().collection.items.front().channels == 1,
                         "processor state round trip retains the mono target metadata");
                channelRoundTripped = true;
                return false;
            }
            playing.store (false);
            require (processor.changeReferenceTarget ({ Action::select, {}, {} }), "clear B target before queuing C");
            stage = 4; started = std::chrono::steady_clock::now(); return false;
        }
        if (stage == 4)
        {
            if (! runtime.checkSelection || runtime.checkSelection->transportPlaying) return false;
            if (! versionChecked)
            {
                if (runtime.versions.empty()) return false;
                require (processor.selectReferenceVersion (runtime.versions.front().id), "choose the real Version before queuing it");
                stage = 7; started = std::chrono::steady_clock::now(); return false;
            }
            if (! unreadableImportStarted)
            {
                const auto bad = root.getChildFile ("unreadable-target.wav");
                require (hypha::storage::writeText (bad, "not audio"), "unreadable product drop fixture");
                panel->filesDropped ({ bad.getFullPathName() }, 0, 0);
                unreadableImportStarted = true; return false;
            }
            if (processor.referenceTargetSnapshot().measuring) return false;
            require (processor.referenceTargetSnapshot().issue == "FILE UNREADABLE", "the real drop reports its failure");
            editor->setSize (300, 200);
            auto* shipping = dynamic_cast<KirinHyphaEditor*> (editor.get());
            require (shipping != nullptr, "the recovery uses the shipping editor");
            hypha::tests::target_editor::refresh (*shipping, {});
            const auto targetFailure = panel->statusTextLayout (panel->footerStatusStrip().getLocalBounds()).line.text;
            require (targetFailure.startsWith ("FILE UNREADABLE") && targetFailure.contains ("Try another WAV or AIFF"),
                     "the compact product keeps the actual failed drop and a concrete next file");
            require (processor.selectReferenceVisualSlot (2) && processor.selectReferenceC()
                && processor.referenceAuditionSnapshot().pendingAudition.waiting(),
                     "the real C button queues a stopped audition");
            hypha::tests::target_editor::refresh (*shipping, {});
            const auto line = panel->statusTextLayout (panel->footerStatusStrip().getLocalBounds()).line;
            require (panel->state().comparisonSlot == 2 && ! line.text.contains ("FILE UNREADABLE")
                && processor.referenceTargetSnapshot().issue == "FILE UNREADABLE",
                "C keeps its audition status while the B import failure is retained");
            require (root.getChildFile ("long-check.wav").appendText ("changed"), "change the queued C fixture source");
            stage = 5; started = std::chrono::steady_clock::now(); return false;
        }
        if (stage == 7)
        {
            if (! runtime.versionArmable) return false;
            require (processor.selectReferenceVisualSlot (1) && processor.selectReferenceB(),
                     "the real V entrance queues a stopped Version");
            require (processor.selectReferenceVersion (runtime.versions.front().id)
                && processor.referenceAuditionSnapshot().switchingSlot == 1, "reselecting the queued Version waits for its switch");
            auto* shipping = dynamic_cast<KirinHyphaEditor*> (editor.get());
            require (shipping && runtime.visualTimeline, "Version switch uses the shipping editor and a live A snapshot");
            auto previous = std::make_shared<hypha::reference_audition::VisualTimeline> (*runtime.visualTimeline);
            previous->aTargetLoudness.lufs = -60; previous->aTargetLoudness.maxTruePeak = -50;
            previous->aTargetTruePeak = -50; previous->aTickChannels = 1;
            hypha::tests::target_editor::holdTimeline (*shipping, previous, {});
            hypha::tests::target_editor::refresh (*shipping, {});
            require (panel->state().comparisonSlot == 1 && panel->state().visualTimeline == previous,
                     "V keeps its prior display while the real switch waits");
            require (processor.changeReferenceTarget ({ Action::select, {}, selected }), "choose B target while V is switching");
            hypha::tests::target_editor::refresh (*shipping, {});
            const auto& shown = panel->state();
            require (shown.comparisonSlot == 3 && ! shown.targetSelected && shown.switchingSlot == 1
                && shown.targets.collection.selected == selected,
                "B target selection preserves the pending V switch and does not replace C");
            processor.selectReferenceA();
            require (processor.changeReferenceTarget ({ Action::select, {}, {} }), "clear B target after the display regression");
            versionChecked = true; stage = 4; started = std::chrono::steady_clock::now(); return false;
        }
        if (stage == 5)
        {
            if (! sourceLossObserved)
            {
                if (! runtime.checkSelection
                    || runtime.checkSelection->auditionPages != hypha::reference_audition::AuditionPageState::sourceUnavailable) return false;
                require (runtime.pendingAudition.waiting() && runtime.pendingAudition.slot == 2
                    && runtime.audibleComparisonSlot == 0 && runtime.checkSelection->sourceFailureReason == "reference_source_changed",
                    "confirmed source loss keeps the queued C silent and selected while retrying");
                hypha::tests::target_editor::serviceProcessor (processor, {});
                hypha::tests::target_editor::serviceProcessor (processor, {});
                const auto waiting = processor.referenceAuditionSnapshot();
                require (waiting.pendingAudition.waiting() && waiting.pendingAudition.slot == 2
                    && waiting.audibleComparisonSlot == 0,
                    "stopped callbacks through the real processor service cannot cancel the queued C during source retry");
                // A changed audio file can recover. A corrupt content-addressed publication
                // is a definite rejection; exercise its independence from B target selection.
                require (checkSourceReceipt.appendText ("changed"), "corrupt only the queued C source receipt");
                sourceLossObserved = true; started = std::chrono::steady_clock::now(); return false;
            }
            if (runtime.pendingAudition.waiting()) return false;
            if (runtime.pendingAudition.stage != hypha::reference_audition::PendingAuditionView::Stage::sourceChanged
                || runtime.pendingAudition.reasonCode != "reference_source_receipt_rejected")
                std::cerr << "Queued C: slot=" << runtime.pendingAudition.slot
                    << " stage=" << static_cast<int> (runtime.pendingAudition.stage)
                    << " reason=" << runtime.pendingAudition.reasonCode
                    << " playing=" << runtime.transportPlaying
                    << " source=" << (runtime.checkSelection ? runtime.checkSelection->rejectionCode : juce::String {}) << '\n';
            require (runtime.pendingAudition.slot == 2
                && runtime.pendingAudition.stage == hypha::reference_audition::PendingAuditionView::Stage::sourceChanged
                && runtime.pendingAudition.reasonCode == "reference_source_receipt_rejected",
                "the queued C ends with a visible source failure");
            require (processor.changeReferenceTarget ({ Action::select, {}, selected }), "choose a B target after the C failure");
            playing.store (true);
            stage = 6; started = std::chrono::steady_clock::now(); return false;
        }
        if (stage == 6)
        {
            if (panel->state().comparisonSlot != 3 || panel->state().targets.collection.selected != selected) return false;
            require (! panel->state().targetSelected && runtime.pendingAudition.slot == 2
                && runtime.pendingAudition.stage == hypha::reference_audition::PendingAuditionView::Stage::sourceChanged,
                "B target selection leaves the C source failure intact");
            juce::XmlElement old ("KirinHyphaState");
            juce::MemoryBlock oldData; juce::AudioProcessor::copyXmlToBinary (old, oldData);
            processor.setStateInformation (oldData.getData(), static_cast<int> (oldData.getSize()));
            processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
            require (processor.referenceTargetSnapshot().collection.items.size() == 1
                && processor.changeReferenceTarget ({ Action::select, {}, {} }),
                "retain the saved numeric fixture without selecting it for the next product scenario");
            processor.editorBeingDeleted (editor.get());
            editor.reset();
            return true;
        }
        return false;
    }
private:
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::MemoryBlock saved;
    juce::File checkSourceReceipt;
    juce::String selected;
    std::uint64_t openedEpoch = 0;
    bool windowChosen = false, compactRequested = false, expanded = false;
    bool presetChosen = false, channelRoundTripped = false;
    bool versionChecked = false, unreadableImportStarted = false, sourceLossObserved = false;
    int stage = 0;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    static hypha::reference_ui::Component* findPanel (juce::Component& root)
    {
        if (auto* panel = dynamic_cast<hypha::reference_ui::Component*> (&root)) return panel;
        for (auto* child : root.getChildren()) if (auto* panel = findPanel (*child)) return panel;
        return nullptr;
    }
    static juce::File writeLongCheck (const juce::File& root)
    {
        require (root.getChildFile ("library").createDirectory().wasOk(), "long Check library fixture");
        const auto file = root.getChildFile ("long-check.wav");
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (file.createOutputStream().release(), 48000, 2, 24, {}, 0));
        juce::AudioBuffer<float> second (2, 48000);
        for (int n = 0; n < 48000; ++n)
            for (int c = 0; c < 2; ++c) second.setSample (c, n, 0.01f * static_cast<float> (std::sin (6.283185307179586 * n / 48.0)));
        require (writer != nullptr, "long Check writer");
        for (int s = 0; s < 30; ++s) require (writer->writeFromAudioSampleBuffer (second, 0, 48000), "long Check PCM");
        writer.reset();
        const auto hash = juce::SHA256 (file).toHexString(), pcm = juce::String::repeatedString ("7", 64);
        auto source = makeRuntimeV2Source (file, hash, pcm);
        source["audio"].getDynamicObject()->setProperty ("total_sample_frames", static_cast<juce::int64> (48000 * 30));
        addRuntimeV2MeasurementSummary (source, -40.0, -40.0);
        const auto receipt = stageRuntimeV2Artifact (root, "sources", source);
        auto preset = bindRuntimeV2PresetToSource ("88888888-8888-4888-8888-888888888884", "99999999-9999-4999-8999-999999999994", receipt, hash, pcm);
        auto* object = preset.getDynamicObject();
        object->setProperty ("format", "kirin_hypha_reference_library_preset"); object->setProperty ("version", "1.0");
        object->removeProperty ("work_id"); object->removeProperty ("source_preset_artifact");
        auto candidate = preset["checks"][0]["candidates"][0];
        candidate.getDynamicObject()->setProperty ("preparation_status", "prepared");
        candidate["cues"][0].getDynamicObject()->setProperty ("start_sample", 0);
        candidate["cues"][0].getDynamicObject()->setProperty ("end_sample", 48000 * 30);
        auto manifest = libraryManifest (root, preset, 1);
        const juce::String recording = "22222222-2222-4222-8222-222222222222", version = "33333333-3333-4333-8333-333333333333";
        const auto fixture = makeWholeSongFixture (root, root.getChildFile ("target-version.wav"), recording, version);
        auto versionPreset = bindRuntimeV2WorkVersionPresetToSource ("88888888-8888-4888-8888-888888888888", "99999999-9999-4999-8999-999999999999",
            fixture.receipt, juce::SHA256 (root.getChildFile ("target-version.wav")).toHexString(), fixture.pcmHash,
            recording, version, fixture.audio.getNumSamples());
        auto* versionObject = versionPreset.getDynamicObject();
        versionObject->setProperty ("format", "kirin_hypha_reference_library_preset"); versionObject->setProperty ("version", "1.0");
        versionObject->removeProperty ("work_id"); versionObject->removeProperty ("source_preset_artifact");
        versionPreset["checks"][0]["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "prepared");
        const auto versions = independentLibraryManifest (root, versionPreset, 2);
        manifest.getDynamicObject()->setProperty ("version", "1.1");
        manifest.getDynamicObject()->setProperty ("versions", versions["versions"]);
        require (writeJson (root.getChildFile ("library/manifest.json"), manifest), "long Check and Version publication");
        return root.getChildFile ("sources").getChildFile (receipt.sha256 + ".json");
    }
};

inline void verifyUnlicensedTargetEntry()
{
    KirinHyphaProcessorBase processor (KirinHyphaProcessorBase::Role::Post);
    hypha::tests::prepareFixtureProcessor (processor, 48000, 480);
    processor.refreshLicenseForUserAction();
    require (! processor.licenseIsOs(), "target license fixture starts without a Kirin OS license");
    using Action = hypha::reference_audition::TargetRequest::Action;
    require (! processor.changeReferenceTarget ({ Action::make, {}, {} })
        && ! processor.changeReferenceTarget ({ Action::importFiles, { "/fixture/audio.wav" }, {} })
        && processor.referenceTargetSnapshot().collection.items.empty(),
        "actual processor actions retain the Reference entitlement boundary");
}

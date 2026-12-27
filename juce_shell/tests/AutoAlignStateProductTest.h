#pragma once
#include "../src/PluginProcessor.h"
#include "../src/HyphaObservatoryContract.h"
#include "TestProcessorStorage.h"
#include "AaxStateHostFixture.h"
#include "EditorProductChecks.h"

namespace hypha::tests::editor_product
{
struct AlignMenuChoice { using Type = void (KirinHyphaEditor::*) (int); friend Type privateMember (AlignMenuChoice); };
template struct PrivateAccess<AlignMenuChoice, &KirinHyphaEditor::handleOperationsMenu>;
struct AlignMenu { using Type = juce::PopupMenu (KirinHyphaEditor::*)(const KirinHyphaProcessorBase::DeviceBufferMenu&); friend Type privateMember (AlignMenu); };
template struct PrivateAccess<AlignMenu, &KirinHyphaEditor::operationsMenu>;
}

// Processor serialization and actual AAX wrapper callbacks, including both host restore orders.
// Output selection is deliberately not part of these settings.
template <typename Require>
void verifyAutoAlignState (juce::AudioProcessor::WrapperType wrapper, Require require)
{
    using Processor = KirinHyphaProcessorBase;
    struct Host final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (! details.nonParameterStateChanged) return;
            ++changes;
        }
        int changes = 0;
    } host;
    for (auto role : { Processor::Role::Pre, Processor::Role::Post })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        Processor original (role);
        juce::MemoryBlock defaults;
        original.getStateInformation (defaults);
        const auto defaultXml = juce::AudioProcessor::getXmlFromBinary (defaults.getData(), static_cast<int> (defaults.getSize()));
        require (defaultXml && !defaultXml->hasAttribute ("live_auto_align"), "default ON is omitted from state");
        auto layout = original.getBusesLayout();
        layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
        layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
        require (original.setBusesLayout (layout), "the host negotiates the stereo MENU workflow");
        hypha::tests::prepareFixtureProcessor (original, 48000, 1024);
        std::unique_ptr<hypha::tests::aax_state::Host> aax;
        if (wrapper == juce::AudioProcessor::wrapperType_AAX)
            aax = std::make_unique<hypha::tests::aax_state::Host> (original);
        std::int32_t initialChanges = 0;
        if (aax) aax->GetNumberOfChanges (&initialChanges);
        original.addListener (&host);
        const auto before = host.changes;
        std::unique_ptr<KirinHyphaEditor> editor;
        if (role == Processor::Role::Post)
        {
            using namespace hypha::tests::editor_product;
            editor.reset (dynamic_cast<KirinHyphaEditor*> (original.createEditorIfNeeded()));
            require (editor != nullptr, "OFF is chosen in the shipping editor");
            const auto menu = (editor.get()->*privateMember (AlignMenu {}))(KirinHyphaProcessorBase::DeviceBufferMenu {});
            bool offered = false;
            for (juce::PopupMenu::MenuItemIterator item (menu, true); item.next();)
                if (item.getItem().itemID == 44) offered = item.getItem().isEnabled && item.getItem().isTicked;
            require (offered, "MENU offers the checked default alignment setting");
            (editor.get()->*privateMember (AlignMenuChoice {})) (44);
            require (!original.liveCompareAutoAlign(), "MENU OFF reaches the actual processor preference");
            original.editorBeingDeleted (editor.get());
            editor.reset();
        }
        else original.setLiveCompareAutoAlign (false);
        original.setLiveCompareAutoAlign (false);
        require (host.changes == before + 1, "OFF marks non-parameter state dirty exactly once");
        original.removeListener (&host);
        juce::MemoryBlock saved;
        if (aax)
        {
            std::int32_t changes = 0;
            require (aax->GetNumberOfChanges (&changes) == 0 && changes == initialChanges + 2,
                     "one OFF callback increments the SDK base counter and the wrapper's dirty counter");
            saved = hypha::tests::aax_state::save (*aax, require);
        }
        else original.getStateInformation (saved);
        const auto offXml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
        require (offXml && offXml->hasAttribute ("live_auto_align") && !offXml->getBoolAttribute ("live_auto_align", true),
                 "the host's saved chunk contains explicit OFF");
        for (bool prepareFirst : { false, true })
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
            Processor restored (role);
            if (prepareFirst) hypha::tests::prepareFixtureProcessor (restored, 48000, 1024);
            if (aax) hypha::tests::aax_state::restore (restored, saved, require);
            else restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
            if (!prepareFirst) hypha::tests::prepareFixtureProcessor (restored, 48000, 1024);
            require (!restored.liveCompareAutoAlign(), "OFF survives a fresh processor and either prepare order");
            juce::MemoryBlock again;
            restored.getStateInformation (again);
            const auto xml = juce::AudioProcessor::getXmlFromBinary (again.getData(), static_cast<int> (again.getSize()));
            require (xml && !xml->getBoolAttribute ("live_auto_align", true), "the reopened OFF state saves as OFF again");
            restored.setStateInformation (defaults.getData(), static_cast<int> (defaults.getSize()));
            require (restored.liveCompareAutoAlign(), "an older state without the setting restores ON");
            require (!restored.liveCompareStatus().active, "restoring settings cannot grant output authority");
            const auto app = restored.postAppSnapshot();
            require (app.generation == 0 && app.matchPercent == 0 && ! app.hearingApp
                     && app.selectedPid <= 1 && ! app.initialAppGainKnown
                     && app.originalWindowTicksPerSource == 0,
                     "a fresh restored processor cannot claim a live APP target, gain, accepted window or audition");
            if (role == Processor::Role::Post)
            {
                namespace obs = hypha::observatory;
                const auto level = obs::stateValue (obs::Domain::level);
                const auto measure = obs::stateValue (obs::Domain::measure);
                namespace nav = hypha::analysis_navigation;
                const auto time = obs::stateValue (obs::Domain::time);
                original.setObservatoryDomainPreference (time);
                for (auto page : {nav::Page::meters, nav::Page::run, nav::Page::perceptual, nav::Page::absolute})
                {
                    original.setTimePagePreference (page);
                    juce::MemoryBlock savedTime;
                    if (aax) savedTime = hypha::tests::aax_state::save (*aax, require);
                    else original.getStateInformation (savedTime);
                    const auto serial = restored.legacyTimeRestoreSerial();
                    if (aax) hypha::tests::aax_state::restore (restored, savedTime, require);
                    else restored.setStateInformation (savedTime.getData(), static_cast<int> (savedTime.getSize()));
                    require (restored.observatoryDomainPreference() == time
                        && restored.legacyTimeRestoreSerial() != serial && restored.timePagePreference() == page,
                        "same TIME domain restores exactly the requested public child display");
                    require (!restored.liveCompareStatus().active && restored.measureFilePresentation() == 0
                        && restored.signalUserGeneration() == 0,
                        "a restored TIME display cannot resume audition, file results or SIGNAL");
                }
                {
                    juce::XmlElement oldTime ("KirinHyphaState");
                    oldTime.setAttribute ("display_state_version", 5);
                    oldTime.setAttribute ("observatory_domain", static_cast<int> (time));
                    juce::MemoryBlock savedTime;
                    juce::AudioProcessor::copyXmlToBinary (oldTime, savedTime);
                    if (aax) hypha::tests::aax_state::restore (restored, savedTime, require);
                    else restored.setStateInformation (savedTime.getData(), static_cast<int> (savedTime.getSize()));
                    require (restored.timePagePreference() == nav::Page::meters,
                        "a legacy TIME slot with no child field still reopens History");
                }
                original.setObservatoryDomainPreference (measure);
                for (uint8_t mode = 0; mode != 3; ++mode)
                {
                    original.setMeasureModePreference (mode);
                    juce::MemoryBlock view;
                    if (aax) view = hypha::tests::aax_state::save (*aax, require);
                    else original.getStateInformation (view);
                    if (aax) hypha::tests::aax_state::restore (restored, view, require);
                    else restored.setStateInformation (view.getData(), static_cast<int> (view.getSize()));
                    juce::MemoryBlock commonChunk;
                    original.getStateInformation (commonChunk);
                    const auto xml = juce::AudioProcessor::getXmlFromBinary (commonChunk.getData(),
                        static_cast<int> (commonChunk.getSize()));
                    require (xml != nullptr && xml->hasTagName ("KirinHyphaState")
                        && xml->getStringAttribute ("observatory_post_page") == "measure",
                        "the current POST stores the Measure page in a distinct extension");
                    // Mirror exactly the old 1.1.58:113–114 and 1.1.59:115–116 state readers.
                    const auto oldDomain = juce::jlimit (0, 4, xml->getIntAttribute ("observatory_domain", 0));
                    require (oldDomain == level, "released old readers land on LEVEL, never REFERENCE");
                    require (restored.observatoryDomainPreference() == measure
                             && restored.measureModePreference() == mode
                             && !restored.restoredMeasureModeDefaulted()
                             && restored.measureFilePresentation() == 0
                             && restored.signalUserGeneration() == 0,
                             "AUTO, SOUND and SIGNAL restore a view, not output permission or a live result");
                }
            }
            // Historical v1.1.58/59 use display state version 5. Omission is reserved here
            // for partial old-state-shaped controls, not an assertion the old writer omitted size.
            for (bool oldHasMatchSpan : { false, true })
                for (const auto* size : { "", "not known", "0", "4" })
                {
                    juce::XmlElement old ("KirinHyphaState");
                    old.setAttribute ("display_state_version", 5);
                    old.setAttribute ("loudness_view", "S");
                    old.setAttribute ("live_auto_align", 0);
                    if (oldHasMatchSpan) old.setAttribute ("live_match_all_played", 1);
                    if (size[0] != '\0') old.setAttribute ("observatory_size", size);
                    old.setAttribute ("keep", 1); // obsolete/unknown, not a format claim
                    old.createNewChildElement ("Keep")->setAttribute ("armed", 1);
                    juce::MemoryBlock preset;
                    juce::AudioProcessor::copyXmlToBinary (old, preset);
                    if (aax) hypha::tests::aax_state::restore (restored, preset, require);
                    else restored.setStateInformation (preset.getData(), static_cast<int> (preset.getSize()));
                    juce::MemoryBlock back; restored.getStateInformation (back);
                    const auto rewritten = juce::AudioProcessor::getXmlFromBinary (
                        back.getData(), static_cast<int> (back.getSize()));
                    const auto width = size[0] == '0' ? 300 : size[0] == '4' ? 900 : 600;
                    require (rewritten && rewritten->getIntAttribute ("observatory_width") == width
                        && rewritten->getStringAttribute ("loudness_view") == "S"
                        && ! restored.liveCompareAutoAlign()
                        && restored.wholeMatchPreferred() == oldHasMatchSpan
                        && ! rewritten->hasAttribute ("keep") && rewritten->getChildByName ("Keep") == nullptr
                        && ! restored.liveCompareStatus().active && restored.measureFilePresentation() == 0,
                        "legacy display facts survive; absent size uses 200%; unknown Keep is not re-saved or resumed");
                }
            // Tagged v1.1.59 (PluginProcessorState.cpp:28–49) used version 5 and
            // wrote explicit dimensions. Start with a passive historical display choice.
            juce::XmlElement shippedShape ("KirinHyphaState");
            shippedShape.setAttribute ("display_state_version", 5);
            shippedShape.setAttribute ("observatory_domain", 0);
            shippedShape.setAttribute ("observatory_target", 1);
            shippedShape.setAttribute ("observatory_size", 2);
            shippedShape.setAttribute ("observatory_width", 600);
            shippedShape.setAttribute ("observatory_height", 400);
            shippedShape.setAttribute ("loudness_view", "S");
            juce::MemoryBlock shippedBytes;
            juce::AudioProcessor::copyXmlToBinary (shippedShape, shippedBytes);
            if (aax) hypha::tests::aax_state::restore (restored, shippedBytes, require);
            else restored.setStateInformation (shippedBytes.getData(), static_cast<int> (shippedBytes.getSize()));
            juce::MemoryBlock migrated; restored.getStateInformation (migrated);
            const auto savedShape = juce::AudioProcessor::getXmlFromBinary (
                migrated.getData(), static_cast<int> (migrated.getSize()));
            require (savedShape && savedShape->getIntAttribute ("observatory_domain") == 0
                && savedShape->getIntAttribute ("observatory_width") == 600
                && savedShape->getIntAttribute ("observatory_height") == 400
                && savedShape->getStringAttribute ("loudness_view") == "S"
                && ! restored.liveCompareStatus().active && restored.measureFilePresentation() == 0,
                "the tagged display shape remains passive and does not create a result");
            restored.releaseResources();
        }
        if (role == Processor::Role::Post)
        {
            // MATCH SPAN is saved with the project too: the MENU action tells the host once per real change.
            using namespace hypha::tests::editor_product;
            editor.reset (dynamic_cast<KirinHyphaEditor*> (original.createEditorIfNeeded()));
            require (editor != nullptr && ! original.wholeMatchPreferred(), "MATCH SPAN is chosen in the shipping editor, from LAST 4 s");
            original.addListener (&host);
            const auto spanBefore = host.changes;
            (editor.get()->*privateMember (AlignMenuChoice {})) (498);
            require (! original.wholeMatchPreferred() && host.changes == spanBefore,
                     "choosing the MATCH SPAN already in use tells the host nothing");
            (editor.get()->*privateMember (AlignMenuChoice {})) (499);
            require (original.wholeMatchPreferred() && host.changes == spanBefore + 1,
                     "MENU ALL PLAYED marks non-parameter state dirty exactly once");
            (editor.get()->*privateMember (AlignMenuChoice {})) (499);
            require (original.wholeMatchPreferred() && host.changes == spanBefore + 1,
                     "choosing ALL PLAYED again is not another change");
            (editor.get()->*privateMember (AlignMenuChoice {})) (498);
            require (! original.wholeMatchPreferred() && host.changes == spanBefore + 2,
                     "MENU LAST 4 s is the next real change");
            original.removeListener (&host);
            original.editorBeingDeleted (editor.get());
            editor.reset();
        }
        original.releaseResources();
    }
}

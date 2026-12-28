#include "../src/HyphaLanguage.h"
#include "../src/HyphaHelpLineBar.h"
#include "../src/HyphaHelpLineText.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaReferenceComponent.h"
#include "../src/HyphaVersionBlindScreen.h"
#include "ReferencePreviewScenario.h"
#include "ReferencePreviewRound2Check.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cstring>
#include <iostream>

// この道具は計測の FFI を結ばない描画の道具。観測の画面が「この測定速度で測れるか」を聞く所
// （paintLevel）だけ、測れる側で答える（値を作らない）。
extern "C" bool kirin_hypha_metric_rate_supported (uint32_t, uint8_t) { return true; }

namespace
{
using hypha::reference_ui::SelectionOption;

struct Failure
{
    const char* code;
};

[[noreturn]] void fail (const char* code)
{
    throw Failure { code };
}

juce::DynamicObject* object (const juce::var& value)
{
    auto* result = value.getDynamicObject();
    if (result == nullptr)
        fail ("reference-preview-request-invalid");
    return result;
}

bool exactProperties (const juce::DynamicObject& value,
                      std::initializer_list<const char*> names)
{
    if (value.getProperties().size() != static_cast<int> (names.size()))
        return false;
    for (const auto* name : names)
        if (! value.hasProperty (name))
            return false;
    return true;
}

void requireExactProperties (const juce::DynamicObject& value,
                             std::initializer_list<const char*> names)
{
    if (! exactProperties (value, names))
        fail ("reference-preview-request-invalid");
}

juce::int64 integer (juce::DynamicObject* value, const char* key)
{
    const auto property = value->getProperty (key);
    if (! property.isInt() && ! property.isInt64())
        fail ("reference-preview-request-invalid");
    return static_cast<juce::int64> (property);
}

juce::String text (juce::DynamicObject* value, const char* key, int maximum = 160)
{
    const auto property = value->getProperty (key);
    if (! property.isString())
        fail ("reference-preview-request-invalid");
    const auto result = property.toString();
    if (result.isEmpty() || result.length() > maximum)
        fail ("reference-preview-request-invalid");
    return result;
}

std::vector<SelectionOption> options (juce::DynamicObject* value)
{
    const auto property = value->getProperty ("options");
    const auto* array = property.getArray();
    if (array == nullptr || array->isEmpty() || array->size() > 64)
        fail ("reference-preview-request-invalid");
    std::vector<SelectionOption> output;
    output.reserve (static_cast<size_t> (array->size()));
    for (const auto& entry : *array)
    {
        auto* item = object (entry);
        requireExactProperties (*item, { "id", "label" });
        const auto id = text (item, "id", 128);
        if (std::any_of (output.begin(), output.end(), [&id] (const auto& option)
            { return option.id == id; }))
            fail ("reference-preview-request-invalid");
        output.push_back ({ id, text (item, "label") });
    }
    return output;
}

std::vector<juce::String> viewBindings (juce::DynamicObject* check)
{
    const auto property = check->getProperty ("view_bindings");
    const auto* array = property.getArray();
    if (array == nullptr || array->size() > 3)
        fail ("reference-preview-request-invalid");
    std::vector<juce::String> output;
    const std::vector<juce::String> allowed {
        "waveform", "spectrum_full", "spectrum_low", "loudness",
        "dynamics", "transient", "stereo"
    };
    for (const auto& entry : *array)
    {
        const auto value = entry.toString();
        if (std::find (allowed.begin(), allowed.end(), value) == allowed.end()
            || std::find (output.begin(), output.end(), value) != output.end())
            fail ("reference-preview-request-invalid");
        output.push_back (value);
    }
    return output;
}

hypha::reference_ui::State stateFromRequest (juce::DynamicObject* root)
{
    requireExactProperties (*root, {
        "schema_version", "locale", "width", "height", "example",
        "preset", "check", "candidate", "cue"
    });
    if (text (root, "schema_version") != "kirin_hypha_reference_preview_request.v1")
        fail ("reference-preview-request-invalid");
    const auto locale = text (root, "locale", 2);
    if ((locale != "ja" && locale != "en")
        || integer (root, "width") != 900
        || integer (root, "height") != 600)
        fail ("reference-preview-request-invalid");
    const auto example = text (root, "example", 16);
    if (example != "normal" && example != "blind")
        fail ("reference-preview-request-invalid");
    auto* preset = object (root->getProperty ("preset"));
    auto* check = object (root->getProperty ("check"));
    auto* candidate = object (root->getProperty ("candidate"));
    auto* cue = object (root->getProperty ("cue"));
    requireExactProperties (*preset, { "id", "label", "options" });
    requireExactProperties (*check, {
        "id", "label", "options", "comparison_mode", "view_bindings"
    });
    requireExactProperties (*candidate, { "id", "label", "options" });
    requireExactProperties (*cue, { "id", "label", "options" });

    hypha::reference_ui::State state;
    state.readiness = hypha::reference_ui::Readiness::ready;
    state.osAccess = hypha::os_access::State::ready;
    state.auditionBuffered = true;
    state.title = text (candidate, "label");
    state.sourceLabel = "REFERENCE PREVIEW";
    state.status = "PREVIEW / DAW INPUT NOT AVAILABLE";
    state.separateComparisons = true;
    state.alignmentLabel = "REFERENCE CUE";
    state.presetId = text (preset, "id", 128);
    state.presetName = text (preset, "label");
    state.presets = options (preset);
    const auto checkId = text (check, "id", 128);
    state.checkLabel = text (check, "label");
    const auto checkOptions = options (check);
    state.comparisonMode = text (check, "comparison_mode", 32);
    state.viewBindings = viewBindings (check);
    state.candidateId = text (candidate, "id", 128);
    state.candidateName = text (candidate, "label");
    state.candidates = options (candidate);
    state.cueId = text (cue, "id", 128);
    state.cueLabel = text (cue, "label");
    state.cues = options (cue);
    const auto hasSelectedId = [] (const auto& selected, const auto& choices)
    {
        return std::any_of (choices.begin(), choices.end(), [&selected] (const auto& option)
            { return option.id == selected; });
    };
    if (! hasSelectedId (state.presetId, state.presets)
        || ! hasSelectedId (checkId, checkOptions)
        || ! hasSelectedId (state.candidateId, state.candidates)
        || ! hasSelectedId (state.cueId, state.cues))
        fail ("reference-preview-request-invalid");
    // ABCV の C（CHECK）の画面（Kirin OS の CHECK の編集画面が「Hypha ではこう見える」を出す）。Check の
    // タブは CHECK SET の Check、曲は選んでいる Check の曲（ほかの Check の曲は要求に無いので、今の曲で並べる）。
    for (const auto& option : checkOptions)
        if (option.id == checkId)
            for (const auto& song : state.candidates)
                state.checks.push_back ({ option.id + "/" + song.id, option.label + "  /  " + song.label });
        else
            state.checks.push_back ({ option.id + "/" + state.candidateId, option.label + "  /  " + state.candidateName });
    state.checkId = checkId + "/" + state.candidateId;
    state.comparisonSlot = 2;
    state.libraryReceived = state.osOnline = true;  // Kirin OS の中のプレビュー。Kirin OS を開く案内は出さない
    state.blindLargeScreen = true;
    // C が聴ける状態として描く（準備の段階と始め方の案内は Hypha 本体が言う。案内で C の画面を覆わない）。
    state.checkStep = hypha::reference_ui::SourceStep::ready;
    state.aAvailable = state.checkReady = state.checkArmable = true;
    state.versionStep = hypha::reference_ui::SourceStep::chooseVersion;
    if (example == "blind")
    {
        // Blind は V（VERSION）の画面から始まる（VERSION BLIND）。表示の例だけで、始めも記録もしない。
        state.comparisonSlot = 1;
        state.blindPhase = hypha::reference_ui::BlindPhase::active;
        state.transportPlaying = true;
        state.status = "BLIND / SOURCE IDENTITY HIDDEN";
    }
    else state.blindPhase = hypha::reference_ui::BlindPhase::unavailable;
    return state;
}

juce::Image render (hypha::reference_ui::State state, bool japanese, int width, int height, bool details)
{
    // 要求の locale（Kirin OS の画面の言語）で描く。Hypha の画面の言語の設定は変えない。
    const hypha::i18n::ScopedLanguage language (japanese ? hypha::i18n::Language::japanese : hypha::i18n::Language::english);
    juce::Component surface;
    hypha::observatory::View shell { hypha::observatory::Role::post };
    hypha::reference_ui::Component reference;
    surface.setSize (width, height);
    reference.setPresentationContext (hypha::presentation::forOutput (
        width, height, hypha::presentation::OutputTarget::referencePreview));
    shell.setBounds (surface.getLocalBounds());
    shell.setDomain (hypha::observatory::Domain::reference);
    if (juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_LIVE_BLIND", {}) == "1")
    {
        hypha::observatory::LiveCompareFooter live;
        live.active = live.matched = live.blindAvailable = true;
        shell.setLocalBlindEntryEnabled (true);
        shell.setLiveCompareFooter (live);
    }
    shell.setConnection ("KIRIN OS", hypha::COL_LED_BLUE,
                         hypha::observatory::ConnectionState::paired);
    surface.addAndMakeVisible (shell);
    reference.setBounds (shell.bodyBounds());
    const bool blind = hypha::reference_ui::isBlindSession (state.blindPhase);
    // 2026-10-04（B-1181）：始めた VERSION BLIND は、Hypha 本体と同じく PRE/POST Blind と同じ画面が窓全体を覆う
    // （REF は Blind の間は何も描かない）。Kirin OS の表示の例も同じ画面で描く。
    hypha::blind_ui::ScreenComponent screen ("version-blind");
    screen.setBounds (surface.getLocalBounds());
    screen.setScreen (hypha::reference_ui::versionBlindScreen (state));
    reference.setState (std::move (state));
    surface.addAndMakeVisible (reference);
    if (juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_CHECK_CHANGED", {}) == "1")
    {
        const auto bounds = reference.getBounds();
        double noticeTimeMs = 0.0;
        reference.checkChangeClock = [&noticeTimeMs] { return noticeTimeMs; };
        reference.setPresentationContext (hypha::presentation::forOutput (900, 600, hypha::presentation::OutputTarget::referencePreview));
        reference.setSize (888, 470);
        auto* chooser = dynamic_cast<juce::ComboBox*> (reference.findChildWithID ("reference-check-choice"));
        if (chooser == nullptr || chooser->getNumItems() < 2) fail ("reference-preview-check-unavailable");
        juce::String selected;
        reference.onSelectCheck = [&selected] (const juce::String& id) { selected = id; };
        chooser->setSelectedId (1, juce::sendNotificationSync);
        if (selected.isEmpty()) fail ("reference-preview-check-unavailable");
        auto next = reference.state(); next.checkId = selected; next.viewBindings = { "spectrum_full" };
        reference.setState (std::move (next)); reference.onSelectCheck = {};
        reference.setPresentationContext (hypha::presentation::forOutput (width, height, hypha::presentation::OutputTarget::referencePreview));
        reference.setBounds (bounds);
        const auto note = reference.statusTextLayout (reference.footerStatusStrip().getLocalBounds()).line.text;
        const auto phrase = hypha::i18n::tr ("%1 is not in this Check; C now uses %2")
            .fromFirstOccurrenceOf ("%1", false, false).upToFirstOccurrenceOf ("%2", false, false);
        const auto alternative = hypha::i18n::tr ("This Check has another song; C now uses %1").upToFirstOccurrenceOf ("%1", false, false);
        if (! note.contains (phrase) && ! note.contains (alternative)) fail ("reference-preview-change-reason-missing");
        noticeTimeMs += 6100.0;
        const auto laterNote = reference.statusTextLayout (reference.footerStatusStrip().getLocalBounds()).line.text;
        if (laterNote.contains (phrase) || laterNote.contains (alternative))
            fail ("reference-preview-change-reason-not-expired");
        const bool expired = juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_CHECK_CHANGED_EXPIRED", {}) == "1";
        reference.checkChangeClock = [expired] { return expired ? 6100.0 : 0.0; };
    }
    if (details)
    {
        if (reference.state().comparisonSlot == 3)
        {
            auto* bar = reference.findChildWithID ("reference-targets");
            auto* targetDetails = bar != nullptr ? dynamic_cast<juce::Button*> (bar->findChildWithID ("reference-target-details")) : nullptr;
            if (targetDetails == nullptr || ! targetDetails->isVisible() || ! targetDetails->onClick)
                fail ("reference-preview-details-unavailable");
            targetDetails->onClick();
        }
        else
        {
        auto* button = dynamic_cast<juce::Button*> (reference.findChildWithID ("reference-check-details"));
        if (button == nullptr || ! button->isVisible() || ! button->onClick) fail ("reference-preview-details-unavailable");
        const auto before = reference.state();
        int changes = 0;
        reference.onMatch = [&changes] { ++changes; };
        reference.onSetFollowA = [&changes] (bool) { ++changes; };
        reference.onSetCheckSong = [&changes] (bool) { ++changes; };
        reference.onSelectCheck = [&changes] (const juce::String&) { ++changes; };
        for (const bool opened : { true, false, true })
        {
            button->onClick();
            const auto& after = reference.state();
            const bool sameGain = std::memcmp (&after.appliedGainDb, &before.appliedGainDb, sizeof (double)) == 0;
            if ((after.comparisonSlot == 2 && after.checkDetailsOpen != opened) || button->getToggleState() != opened
                || changes != 0 || after.checkId != before.checkId
                || after.cueId != before.cueId || after.followA != before.followA || after.song.chosen != before.song.chosen
                || after.bSelected != before.bSelected || after.audibleComparisonSlot != before.audibleComparisonSlot || ! sameGain
                || after.comparisonMode != before.comparisonMode || after.viewBindings != before.viewBindings)
                fail ("reference-preview-details-changed-comparison");
        }
        reference.onMatch = {}; reference.onSetFollowA = {}; reference.onSetCheckSong = {}; reference.onSelectCheck = {};
        if (reference.state().comparisonSlot == 1)
        {
            const auto view = juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_V_VIEW", {});
            auto* choice = dynamic_cast<juce::ComboBox*> (reference.findChildWithID ("reference-check-choice"));
            if (choice != nullptr && view == "whole") choice->setSelectedId (1, juce::sendNotificationSync);
            if (choice != nullptr && view == "dynamics") choice->setSelectedId (3, juce::sendNotificationSync);
            if (choice != nullptr && view == "movement") choice->setSelectedId (6, juce::sendNotificationSync);
            if (choice != nullptr && view == "attack") choice->setSelectedId (7, juce::sendNotificationSync);
            if (choice != nullptr && view == "onset") choice->setSelectedId (8, juce::sendNotificationSync);
            if (choice != nullptr && view == "correlation") choice->setSelectedId (9, juce::sendNotificationSync);
        }
        }
    }
    if (blind)
    {
        surface.addAndMakeVisible (screen);
        const auto* source = screen.findChildWithID ("version-blind-source-1");
        const auto* end = screen.findChildWithID ("version-blind-end");
        if (source == nullptr || end == nullptr || ! source->isVisible() || ! end->isVisible())
            fail ("reference-preview-render-failed");  // Blind の例が空の絵にならない
    }
    juce::Image image (juce::Image::ARGB, surface.getWidth(), surface.getHeight(), true);
    juce::Graphics graphics (image);
    surface.paintEntireComponent (graphics, true);
    const auto helpPreview = juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_DETAILS_HELP", {});
    if (helpPreview.isNotEmpty())
    {
        const auto* button = reference.findChildWithID ("reference-check-details");
        if (button == nullptr || ! button->isVisible()) fail ("reference-preview-help-unavailable");
        const auto help = reference.helpAt (button->getBounds().getCentre());
        if (help.isEmpty()) fail ("reference-preview-help-unavailable");
        hypha::HelpLineBar bar;
        const auto footer = shell.footerBounds();
        bar.show (hypha::help_line::forLine (help, true), footer, footer, hypha::presentation::forEditor (width, height));
        const auto before = japanese && helpPreview == "before";
        const hypha::i18n::ScopedLanguage shown (before ? hypha::i18n::Language::english
                                                         : japanese ? hypha::i18n::Language::japanese : hypha::i18n::Language::english);
        const juce::Graphics::ScopedSaveState saved (graphics);
        graphics.reduceClipRegion (footer);
        graphics.setOrigin (bar.getX(), bar.getY()); bar.paint (graphics);
    }
    return image;
}
}

int main (int argc, char** argv)
{
    try
    {
        juce::ScopedJuceInitialiser_GUI initialise;
        if (argc != 3)
            fail ("reference-preview-arguments-invalid");
        const juce::File input { juce::String::fromUTF8 (argv[1]) };
        const juce::File output { juce::String::fromUTF8 (argv[2]) };
        if (! input.existsAsFile() || input.getSize() < 2 || input.getSize() > 65'536)
            fail ("reference-preview-request-invalid");
        const auto request = juce::JSON::parse (input.loadFileAsString());
        if (request.isVoid())
            fail ("reference-preview-request-invalid");
        if (output.existsAsFile() && ! output.deleteFile())
            fail ("reference-preview-output-failed");
        juce::FileOutputStream stream { output };
        auto state = previewScenario (stateFromRequest (object (request)));
        if (juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_V", {}).isNotEmpty())
            state.blindLargeScreen = previewWidth() >= 900;
        if (juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_VERIFY", {}) == "1" && ! verifyPreviewRound2 (state))
            fail ("reference-preview-round2-check-failed");
        if (! stream.openedOk()
            || ! juce::PNGImageFormat().writeImageToStream (
                render (state, request["locale"] == juce::var ("ja"),
                        previewWidth(), previewWidth() * 2 / 3, previewDetails()), stream))
            fail ("reference-preview-output-failed");
        std::cout << "{\"renderer_version\":\"1.0.0\"}\n";
        return EXIT_SUCCESS;
    }
    catch (const Failure& failure)
    {
        std::cerr << failure.code << '\n';
        return EXIT_FAILURE;
    }
    catch (...)
    {
        std::cerr << "reference-preview-render-failed\n";
        return EXIT_FAILURE;
    }
}

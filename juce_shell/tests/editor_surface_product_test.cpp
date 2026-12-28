#include "../src/PluginEditor.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTimePageNavigation.h"
#include "../src/HyphaSpectrumGeometry.h"
#include <algorithm>
#include <typeinfo>
#include "../src/HyphaReferenceAccessPanel.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaMaximumPeakDisplay.h"
#include "ReferenceValidationStorageSandbox.h"
#include "LiveTimingFixtureAccess.h"
#include "../src/update/UpdateBuildTrust.h"
#include "EditorProductChecks.h"
#include "EditorEntryReachability.h"
#include "EditorHiddenAutoCheck.h"
#include "SpaceLiveProductCheck.h"
#include "EditorOrdinaryLayoutPartition.h"
#include "ObservatoryHelpLineCheck.h"
#include "ReferenceStatusPlacementCheck.h"
#include "StoppedFamilyTableCheck.h"
#include "SpectrumLowScopeContract.h"
#include "HeaderReferenceExitTest.h"
#include "LuProcessorEditorTest.h"
#include "WatchTransientEditorProbe.h"
#include "WatchTransientLinkedProbe.h"
#include <thread>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <type_traits>
#if JUCE_MAC
void initialiseBlindProductHostApplication();
#endif
namespace { using Processor = KirinHyphaProcessorBase;
static_assert (std::is_same_v<decltype (&Processor::selectReferenceB), bool (Processor::*)()>);
static_assert (std::is_same_v<decltype (&Processor::selectReferenceC), bool (Processor::*)()>);
using Domain = hypha::observatory::Domain;
using AnalysisPage = hypha::analysis_navigation::Page;
template <typename T> T* component (juce::Component& parent)
{
    if (auto* result = dynamic_cast<T*> (&parent)) return result;
    for (auto* child : parent.getChildren())
        if (auto* result = component<T> (*child)) return result;
    return nullptr;
}
juce::Component* find (juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren())
        if (auto* result = find (*child, id)) return result;
    return nullptr;
}
template <class Tag, typename Tag::Type Member> struct TestAccess
{
    friend typename Tag::Type testMember (Tag) { return Member; }
};

struct SetAnalysisPage
{
    using Type = void (KirinHyphaEditor::*) (AnalysisPage);
    friend Type testMember (SetAnalysisPage);
};
template struct TestAccess<SetAnalysisPage, &KirinHyphaEditor::setAnalysisPage>;

struct SetObservatoryDomain
{
    using Type = void (KirinHyphaEditor::*) (Domain);
    friend Type testMember (SetObservatoryDomain);
};
template struct TestAccess<SetObservatoryDomain, &KirinHyphaEditor::setObservatoryDomain>;

struct FreezeCapture
{
    using Type = hypha::capture::Snapshot (KirinHyphaEditor::*) (int, int);
    friend Type testMember (FreezeCapture);
};
template struct TestAccess<FreezeCapture, &KirinHyphaEditor::freezeObservatoryCapture>;

int differentPixels (const juce::Image& first, const juce::Image& second,
                     juce::Rectangle<int> area)
{
    area = area.getIntersection (first.getBounds()).getIntersection (second.getBounds());
    int changed = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (first.getPixelAt (x, y) != second.getPixelAt (x, y)) ++changed;
    return changed;
}

#include "EditorRecordPresentationCheck.h"
#include "EditorShellRepairChecks.h"

struct HostClock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (recording);
        info.setIsRecording (recording);
        info.setTimeInSamples (position);
        return info;
    }
    bool recording = false;
    std::int64_t position = 0;
};

#include "VuTapProductCheck.h"
void verifySavedReferenceChoices()
{
    juce::XmlElement xml ("KirinHyphaState");
    hypha::reference_audition::ReferenceComparisonSettings settings;
    settings.version = { "preset-b", "check-b", "candidate-b", "cue-b" };
    settings.check = { "preset-c", "check-c", "candidate-c", "cue-c" }; settings.aWindows.check = hypha::reference_audition::AWindowChoice::all;
    settings.overlay = { true, hypha::reference_audition::BalanceOverlay::Drawing::shape, { { "preset-b/check-b/candidate-b", 2 }, { "target-1a", 0 } }, true };
    settings.write (xml);
    juce::MemoryBlock bytes;
    juce::AudioProcessor::copyXmlToBinary (xml, bytes);
    auto restoredOwner = std::make_unique<Processor> (Processor::Role::Post);
    auto& restored = *restoredOwner;
    restored.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
    juce::MemoryBlock saved;
    restored.getStateInformation (saved);
    const auto output = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    require (output != nullptr, "Reference host XML state round trip");
    const auto choices = hypha::reference_audition::ReferenceComparisonSettings::read (*output);
    require (choices.version.target() == settings.version.target()
        && choices.check.target() == settings.check.target() && choices.aWindows.check == settings.aWindows.check
        && choices.overlay == settings.overlay, "shipping processor retains B/C and B's overlay before prepare");
    require (! restored.referenceAuditionSnapshot().bSelected, "restoring the processor never selects reference audio");
}

#include "DisplayWindowsProductTest.h"
void verifyPairHeaderAtEverySize (const juce::File& previews)
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto processorOwner = std::make_unique<Processor> (Processor::Role::Post);
    auto& processor = *processorOwner;
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    auto editor = std::unique_ptr<KirinHyphaEditor> (
        dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
    require (editor != nullptr, "POST editor opens for pair-header geometry");
    auto* name = component<hypha::EditableName> (*editor);
    auto* dropdown = component<hypha::PairDropdownButton> (*editor);
    require (name != nullptr && dropdown != nullptr,
             "shipping pair label and menu target both exist");
    hypha::tests::editor_product::renderPairBadges (*editor, *name); require (name->getParentComponent() == dropdown->getParentComponent(),
             "pair label and menu use one coordinate space");
    for (const auto preset : hypha::observatory::sizePresets)
    {
        editor->setSize (preset.width, preset.height);
        const auto context = hypha::presentation::forEditor (preset.width, preset.height);
        const auto style = hypha::typography::resolve (
            context, hypha::typography::TextRole::selector);
        const auto required = hypha::text_style::requiredWidth (
            hypha::monoFont (context, hypha::typography::TextRole::selector), "PAIR", style);
        require (dropdown->getWidth() == hypha::ui_contract::pairDropdownWidth,
                 "pair menu retains its 28 px target");
        require (! name->getBounds().intersects (dropdown->getBounds()),
                 "pair label never intersects the down-arrow target");
        require (name->getWidth() >= required,
                 "PAIR remains fully paintable beside the down arrow");
        name->setModelName ("PAIR");
        const auto pair = name->createComponentSnapshot (name->getLocalBounds());
        if (previews != juce::File())
        {
            require (previews.createDirectory().wasOk(), "pair-header preview directory");
            auto output = previews.getChildFile (
                "post-pair-header-" + juce::String (preset.width) + ".png").createOutputStream();
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
            require (output != nullptr && output->setPosition (0) && output->truncate().wasOk(),
                     "pair-header preview output");
            require (juce::PNGImageFormat().writeImageToStream (image, *output),
                     "pair-header preview PNG");
        }
        name->setModelName ("PAI");
        const auto pai = name->createComponentSnapshot (name->getLocalBounds());
        require (differentPixels (pair, pai, pair.getBounds()) > 4,
                 "the final R is visible rather than clipped beneath the down arrow");
    }
    processor.editorBeingDeleted (editor.get());
    editor.reset();
    processor.releaseResources();
}
// The five layouts and one magnified step (450% on DPI 2), whose hits cross the view's scale.
constexpr std::array<hypha::observatory::EditorSize, 6> surfaceSizes {{
    { 300, 200 }, { 375, 250 }, { 450, 300 }, { 600, 400 }, { 900, 600 }, { 1350, 900 } }};
// Exercise the shipping editor's refresh timer, sibling z-order and hit routing together.
// Calling a detached View's onClick cannot detect another pane covering the VU exit.
class SurfaceContract final : private juce::Timer
{
public:
    explicit SurfaceContract (juce::File output) : previews (std::move (output))
    {
        started = std::chrono::steady_clock::now();
        nextCase();
        startTimer (20);
    }
    ~SurfaceContract() override { stopTimer(); closeProcessor(); }
    bool passed = false;
private:
    void closeEditor()
    {
        if (editor) processor->editorBeingDeleted (editor.get());
        editor.reset();
        view = nullptr;
    }
    void openEditor()
    {
        editor.reset (processor->createEditorIfNeeded());
        require (editor != nullptr, "shipping editor opens");
        const auto size = surfaceSizes[sizeIndex];
        editor->setSize (size.width, size.height);
        editor->setVisible (true);
        view = component<hypha::observatory::View> (*editor);
        require (view != nullptr, "shipping Observatory exists");
    }
    void closeProcessor()
    {
        closeEditor();
        if (processor) processor->releaseResources();
        processor.reset();
    }
    void nextCase()
    {
        closeProcessor();
        // Start with the exact failing Reference -> VU route, then all other domains/roles.
        static constexpr Domain domains[] { Domain::reference, Domain::level,
            Domain::time, Domain::frequency, Domain::space };
        const auto domain = domains[domainIndex];
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        processor = std::make_unique<Processor> (pre ? Processor::Role::Pre : Processor::Role::Post);
        processor->setObservatoryDomainPreference (hypha::observatory::stateValue (domain));
        processor->setHybridVuOnRecordPreference (true);
        processor->setPlayHead (&clock);
        processor->setNonRealtime (false);
        hypha::tests::prepareFixtureProcessor (*processor, 48000, 960);
        openEditor();
        stage = 0;
        changed = std::chrono::steady_clock::now();
        std::cout << "role=" << (pre ? "PRE" : "POST") << " domain=" << domainIndex
                  << " width=" << editor->getWidth() << std::endl;
    }
    juce::Button& vuButton()
    {
        auto* button = dynamic_cast<juce::Button*> (find (*editor, "observatory-hybrid-vu"));
        require (button != nullptr && button->isEnabled(), "VU control exists and is enabled");
        for (auto* ancestor = static_cast<juce::Component*> (button); ancestor != nullptr;
             ancestor = ancestor->getParentComponent())
            require (ancestor->isVisible(), "VU control and every ancestor are visible");
        const auto point = editor->getLocalPoint (button, button->getLocalBounds().getCentre());
        require (editor->getComponentAt (point) == button,
                 "VU control receives the actual pointer hit after the editor refresh");
        return *button;
    }
    void verifySurface (bool vu)
    {
        require (view->hybridVuVisible() == vu, "expected normal/VU surface");
        vuButton();
        if (auto* access = component<hypha::reference_ui::AccessPanel> (*editor))
        {
            require (! access->isVisible() || (! vu && view->domain() == Domain::reference),
                     "Reference access never covers VU or another domain");
            if (access->isVisible())
                require (access->getBounds() == view->analysisBodyBounds(), "Reference returns to its body bounds");
        }
        require (processor->getLatencySamples() == 0, "display transitions retain zero latency");
        // 2026-10-04：足元の段がある大きさでは、REF の状態の行は足元の左（ほかの画面の LIVE／HOLD と同じ場所）。
        // 知らせと承認のボタンが重なるときだけ REF の一番下へ戻す。足元の段が無い大きさでは REF の一番下。
        // 2026-10-06：規則を試験の中で計算し直さず、知らせ・ボタンのある場面を作って置き場所を確かめる。
        if (! pre && ! vu && view->domain() == Domain::reference)
            if (auto* panel = component<hypha::reference_ui::Component> (*editor);
                panel != nullptr && dynamic_cast<KirinHyphaEditor*> (editor.get()) != nullptr)
                hypha::tests::editor_product::verifyReferenceStatusPlacementShown (
                    *dynamic_cast<KirinHyphaEditor*> (editor.get()), *view, *panel,
                    ! view->statusStripFolded() && ! view->statusStripBounds().isEmpty());
        if (! vu)
        {
            // A connection may arrive after the editor has laid out an empty guide rail.
            // Exercise that transition through the shipping hierarchy, including VU return.
            view->setGuide ("CONNECT  Saved Work", {}, true);
            auto* guide = dynamic_cast<juce::Button*> (&view->guideDetailsAnchor());
            require (guide != nullptr && guide->isVisible() && ! guide->getBounds().isEmpty(),
                     "late connection action is visible");
            const auto point = editor->getLocalPoint (guide, guide->getLocalBounds().getCentre());
            require (editor->getComponentAt (point) == guide, "one guide action owns the actual pointer hit");
        }
    }
    void preview (const char* state)
    {
        if (previews == juce::File() || pre || domainIndex != 0) return;
        require (previews.createDirectory().wasOk(), "preview directory");
        const auto name = "post-reference-" + juce::String (state) + "-" + juce::String (editor->getWidth());
        auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        juce::FileOutputStream output (previews.getChildFile (name + ".png"));
        require (output.openedOk() && output.setPosition (0) && output.truncate().wasOk(), "preview output");
        require (juce::PNGImageFormat().writeImageToStream (image, output), "preview PNG");
    }
    void timerCallback() override
    {
        // 48 cases, slow at 450% on the Windows software renderer and on a virtual macOS timer: a hang, not a slow case.
        require (std::chrono::steady_clock::now() - started < std::chrono::seconds (270), "surface round trip timeout");
        buffer.clear();
        processor->processBlock (buffer, midi);
        clock.position += buffer.getNumSamples();
        require (buffer.getMagnitude (0, buffer.getNumSamples()) == 0.0f, "display keeps silent A input unchanged");
        const auto elapsed = std::chrono::steady_clock::now() - changed;
        if (elapsed < std::chrono::milliseconds (180)) return;
        // Button commands and the editor's timer are separate message-loop events.
        // Wait for the requested transition before asserting sibling hit routing;
        // a loaded CI runner need not dispatch both within a fixed 180 ms window.
        const bool expectedVu = stage == 1 || stage == 2 || stage == 4;
        if (view->hybridVuVisible() != expectedVu)
        {
            if (elapsed < std::chrono::seconds (2)) return;
            std::cerr << "stage=" << stage << " expected VU=" << expectedVu
                      << " actual VU=" << view->hybridVuVisible() << '\n';
            require (false, "requested surface transition did not arrive");
        }
        switch (stage)
        {
            case 0: verifySurface (false); vuButton().triggerClick(); break;
            case 1:
                preview ("vu");
                verifySurface (true);
                closeEditor(); openEditor();
                break;
            case 2: verifySurface (true); vuButton().triggerClick(); break;
            case 3:
                verifySurface (false); preview ("returned");
                clock.recording = true;
                break;
            case 4: verifySurface (true); vuButton().triggerClick(); break;
            case 5: verifySurface (false); clock.recording = false; break;
            case 6:
                verifySurface (false);
                ++completed;
                if (++sizeIndex == surfaceSizes.size())
                {
                    sizeIndex = 0;
                    ++domainIndex;
                    if (pre && domainIndex == 3) ++domainIndex; // PRE has no FREQ.
                    if (domainIndex == 5)
                    {
                        if (pre)
                        {
                            passed = true;
                            std::cout << "PASS surface cases=" << completed << std::endl;
                            stopTimer();
                            juce::MessageManager::getInstance()->stopDispatchLoop();
                            return;
                        }
                        pre = true; domainIndex = 1; // PRE has no Reference.
                    }
                }
                nextCase();
                return;
        }
        ++stage;
        changed = std::chrono::steady_clock::now();
    }
    juce::File previews;
    HostClock clock;
    juce::AudioBuffer<float> buffer { 2, 960 };
    juce::MidiBuffer midi;
    std::unique_ptr<Processor> processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    hypha::observatory::View* view = nullptr;
    std::chrono::steady_clock::time_point started, changed;
    std::size_t sizeIndex = 0;
    int domainIndex = 0, stage = 0, completed = 0;
    bool pre = false;
};
}
// TIME's tab row: one rectangle per tab decides what is drawn, what a pointer hits and what
// accessibility reports, at every size and whether or not HISTORY's range / scale controls
// narrow the row. A press on the right part of SHARP must never land on LIVE.
void verifyTimeTabGeometry()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto processorOwner = std::make_unique<Processor> (Processor::Role::Post);
    auto& processor = *processorOwner;
    processor.setObservatoryDomainPreference (hypha::observatory::stateValue (Domain::time));
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    auto editor = std::unique_ptr<KirinHyphaEditor> (
        dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
    require (editor != nullptr, "POST editor opens for the TIME tab row");
    editor->setVisible (true);
    (editor.get()->*testMember (SetObservatoryDomain {})) (Domain::time);
    for (const auto preset : hypha::observatory::sizePresets)
        for (const auto page : { AnalysisPage::meters, AnalysisPage::perceptual, AnalysisPage::absolute })
        {
            editor->setSize (preset.width, preset.height);
            (editor.get()->*testMember (SetAnalysisPage {})) (page);
            auto* navigation = component<hypha::TimePageNavigation> (*editor);
            auto* view = component<hypha::observatory::View> (*editor);
            require (navigation != nullptr && view != nullptr && navigation->isVisible(), "TIME shows its tab row");
            const auto row = editor->getLocalArea (view, view->timeNavigationBounds());
            require (editor->getLocalArea (navigation, navigation->getLocalBounds()) == row,
                     "the tab row is exactly the view's TIME navigation row");
            if (! navigation->isDirect()) continue; // 100%: one cycling control, no tabs
            juce::Array<juce::Component*> tabs;
            for (auto* child : navigation->getChildren())
                if (child->isVisible()) tabs.add (child);
            std::sort (tabs.begin(), tabs.end(), [] (auto* a, auto* b) { return a->getX() < b->getX(); });
            require (tabs.size() == navigation->visibleDirectTabCount() && tabs.size() >= 4, "every TIME tab is a visible child");
            const auto snapshot = editor->createComponentSnapshot (editor->getLocalBounds());
            int previousRight = row.getX();
            for (auto* tab : tabs)
            {
                const auto bounds = editor->getLocalArea (tab, tab->getLocalBounds());
                require (bounds.getX() == previousRight && bounds.getY() == row.getY()
                         && bounds.getHeight() == row.getHeight(), "the tabs tile the row in order without gaps or overlaps");
                previousRight = bounds.getRight();
                for (const int x : { bounds.getX() + 1, bounds.getCentreX(), bounds.getRight() - 2 })
                    if (auto* hit = editor->getComponentAt (x, bounds.getCentreY()); hit != tab)
                    {
                        const auto* other = dynamic_cast<juce::Button*> (hit);
                        std::cerr << "TIME tab hit: " << preset.width << "x" << preset.height << " page " << static_cast<int> (page)
                                  << " tab " << dynamic_cast<juce::Button*> (tab)->getButtonText() << " bounds " << bounds.toString()
                                  << " at x=" << x << " hit " << (hit == nullptr ? juce::String ("none") : other ? other->getButtonText()
                                      : hit->getComponentID().isNotEmpty() ? hit->getComponentID() : juce::String (typeid (*hit).name())) << '\n';
                        require (false, "the pointer hits the tab whose rectangle it is in, up to its right edge");
                    }
                // Its label is drawn inside its own rectangle: the boundary columns stay empty.
                const auto bright = [&] (int x, int y) { return snapshot.getPixelAt (x, y).getPerceivedBrightness() > 0.35f; };
                int first = bounds.getRight(), last = bounds.getX();
                for (int y = bounds.getY() + 1; y < bounds.getBottom() - 2; ++y)
                    for (int x = bounds.getX(); x < bounds.getRight(); ++x)
                        if (bright (x, y)) { first = std::min (first, x); last = std::max (last, x); }
                require (first < last && first > bounds.getX() + 1 && last < bounds.getRight() - 2,
                         "the tab's label lies inside its rectangle, clear of the neighbouring tab");
            }
            require (previousRight == row.getRight(), "the last tab ends where the row ends");
            // HISTORY's range / scale controls share the row's height to its right; they never
            // overlap the tabs and take their own hits.
            int controls = 0;
            for (auto* child : view->getChildren())
            {
                const auto bounds = editor->getLocalArea (child, child->getLocalBounds());
                if (! child->isVisible() || dynamic_cast<juce::Button*> (child) == nullptr
                    || bounds.getBottom() <= row.getY() || bounds.getY() >= row.getBottom()) continue;
                require (! bounds.intersects (row) && editor->getComponentAt (bounds.getCentre()) == child,
                         "a control beside the TIME tab row sits outside it and takes its own hits");
                ++controls;
            }
            require ((page == AnalysisPage::meters) == (controls > 0),
                     "HISTORY alone shows the range / scale controls beside the tabs");
        }
}
#include "Path2QuickStopProductTest.h"
#include "EditorEntryChoiceCheck.h"
int main (int argc, char** argv)
{
    ReferenceValidationStorageSandbox sandbox;
    hypha::tests::editor_product::ScopedChainTimingStorage chainTimingStorage (sandbox.directory());
    // macOS JUCE resolves the home without HOME; keep PRE display files out of the real Kirin OS.
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
   #if JUCE_MAC
    initialiseBlindProductHostApplication();
   #endif
    juce::ScopedJuceInitialiser_GUI init;
    hypha::i18n::holdLanguage (true); // The simulated wrappers start in English (INV-S40).
    if (argc == 2) if (const auto code = hypha::tests::editor_product::ordinary_layout::runPartition (argv[1])) return *code;
    if (argc == 3 && juce::String (argv[1]) == "--first-run-screens") return hypha::tests::first_run::run (juce::File (argv[2])); if (argc == 2 && juce::String (argv[1]) == "--reference-entry-only") return hypha::tests::entry_choice::run();
    if (argc > 1 && juce::String (argv[1]) == "--path2-full-stop-only") return path2_quick::run (true);
    if (argc > 1 && juce::String (argv[1]) == "--path2-quick-stop-only") return path2_quick::run();
    if (argc > 1 && juce::String (argv[1]) == "--queued-start-restore-only") { hypha::tests::editor_product::verifyWaitingRequests(); return EXIT_SUCCESS; } if (argc > 1 && juce::String (argv[1]) == "--header-reference-only") { hypha::tests::editor_product::verifyHeaderReferenceExitProduct (sandbox.directory()); return EXIT_SUCCESS; }
    if (argc > 1 && juce::String (argv[1]) == "--automatic-notice-only") return hypha::tests::editor_product::runAutomaticNoticeDelivery(); if (argc > 1 && juce::String (argv[1]) == "--reference-compact-notice-only") { hypha::tests::editor_product::verifyCompactReferenceNotices(); return EXIT_SUCCESS; }
    if (argc > 1 && juce::String (argv[1]) == "--reference-room-size-only") { hypha::tests::editor_product::verifyReferenceRoomSize(); hypha::tests::editor_product::verifyReferenceHostShrinkNotice(); return EXIT_SUCCESS; }
    if (argc > 1 && juce::String (argv[1]) == "--shell-repairs-only")
    {
        verifyEditorShellRepairs();
        std::cout << "Editor shell repairs: PASS (PRE/POST, 3 Blind screens, host-thread restore)\n";
        return EXIT_SUCCESS;
    }
    if (argc > 1 && juce::String (argv[1]) == "--lu-processor-only") { hypha::tests::editor_product::verifyLuProcessorEditor (sandbox.directory()); return EXIT_SUCCESS; } if (argc > 1 && juce::String (argv[1]) == "--ordinary-text-fit-matrix-only") { hypha::tests::editor_product::reportOrdinaryTextFitMatrix(); return EXIT_SUCCESS; }
    if (std::getenv ("KIRIN_HYPHA_DISPLAY_SETTINGS_ONLY") != nullptr) { verifyDisplaySettingsProduct(); return EXIT_SUCCESS; } if (argc > 1 && juce::String (argv[1]) == "--watch-transient-only") { hypha::tests::editor_product::verifyWatchTransientEditor (sandbox.directory()); hypha::tests::watch_linked_product::verifyIfMac(); return EXIT_SUCCESS; }
    verifyVuTapProduct(); hypha::tests::editor_product::verifySpaceLiveProduct(); verifyRecordBodyOwnership(); hypha::tests::editor_product::verifyAutomaticNoticeDelivery(); hypha::tests::editor_product::verifyCompactReferenceNotices();
    hypha::tests::editor_product::verifyHiddenAutoStops();
    hypha::tests::editor_product::verifyLiveInputThroughMusicalRests();
    hypha::tests::editor_product::verifyFoldedFeedbackStrip();
    hypha::tests::editor_product::verifyEveryControlReachable();
    const auto report = [] (const char* stage) {
        std::cout << "Editor surface checkpoint: " << stage << std::endl;
    };
    report ("reach returned; chain footer begin");
    hypha::tests::editor_product::verifyChainTimingFooterSwitch();
    report ("chain footer returned");
    // The magnified editor, the resize grip and the language switch run as their own
    // kirin_editor_ordinary_* tests (EditorOrdinaryLayoutPartition.h), each with its own limit.
    verifySavedReferenceChoices(); verifyDisplayWindowsProduct(); hypha::tests::editor_product::verifyLuProcessorEditor (sandbox.directory());
    verifyEditorShellRepairs(); verifyTimeTabGeometry(); hypha::tests::editor_product::verifyHeaderSelectorsProduct(); hypha::tests::editor_product::verifyHeaderReferenceExitProduct (sandbox.directory());
    const auto previews = juce::File (argc > 1 ? juce::String (argv[1]) : juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_UI_REFINEMENT_DIR", {}));
    verifyPairHeaderAtEverySize (previews);
    hypha::tests::editor_product::verifyObservatoryHelpLine (previews); hypha::tests::editor_product::verifyActionRefusal (previews); hypha::tests::editor_product::verifyStoppedFamilyTable();
    auto contract = std::make_unique<SurfaceContract> (previews);
    juce::MessageManager::getInstance()->runDispatchLoop();
    return contract && contract->passed ? EXIT_SUCCESS : EXIT_FAILURE;
}

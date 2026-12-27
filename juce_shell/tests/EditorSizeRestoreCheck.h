#pragma once
// A new editor opens at 200%. A saved size still wins, whether the host restores the state before it
// opens the editor or after it (the editor first, then a state on another page), and a state that
// holds no size opens at the same 200% default.
#include "EditorProductChecks.h"
#include "TestProcessorStorage.h"
#include "../src/reference_audition/ReferenceComparisonController.h"

namespace hypha::tests::editor_product
{
struct RefreshObservatory
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type privateMember (RefreshObservatory);
};
template struct PrivateAccess<RefreshObservatory, &KirinHyphaEditor::refreshObservatory>;

struct LocalBlindOpen
{
    using Type = bool KirinHyphaEditor::*;
    friend Type privateMember (LocalBlindOpen);
};
template struct PrivateAccess<LocalBlindOpen, &KirinHyphaEditor::localBlindOpen>;
struct LayoutLocalBlind
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type privateMember (LayoutLocalBlind);
};
template struct PrivateAccess<LayoutLocalBlind, &KirinHyphaEditor::layoutLocalBlindProduct>;
struct ReturnFromLocalBlind
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type privateMember (ReturnFromLocalBlind);
};
template struct PrivateAccess<ReturnFromLocalBlind, &KirinHyphaEditor::returnFromLocalBlindSize>;
struct EnsureReferenceRoom
{
    using Type = bool (KirinHyphaEditor::*)();
    friend Type privateMember (EnsureReferenceRoom);
};
template struct PrivateAccess<EnsureReferenceRoom, &KirinHyphaEditor::ensureReferenceRoom>;
struct EditorDomain
{
    using Type = observatory::Domain KirinHyphaEditor::*;
    friend Type privateMember (EditorDomain);
};
template struct PrivateAccess<EditorDomain, &KirinHyphaEditor::observatoryDomain>;
struct ReferencePane
{
    using Type = reference_ui::Component KirinHyphaEditor::*;
    friend Type privateMember (ReferencePane);
};
template struct PrivateAccess<ReferencePane, &KirinHyphaEditor::referenceView>;
struct EditorToast
{
    using Type = juce::String KirinHyphaEditor::*;
    friend Type privateMember (EditorToast);
};
template struct PrivateAccess<EditorToast, &KirinHyphaEditor::toastText>;
struct ReferenceControllerAccess
{
    using Type = std::shared_ptr<reference_audition::ReferenceComparisonController> Processor::*;
    friend Type privateMember (ReferenceControllerAccess);
};
template struct PrivateAccess<ReferenceControllerAccess, &Processor::referenceAuditionController>;
struct CreateReferenceControllerAccess
{
    using Type = void (Processor::*)();
    friend Type privateMember (CreateReferenceControllerAccess);
};
template struct PrivateAccess<CreateReferenceControllerAccess, &Processor::createReferenceAuditionController>;
struct StartOwnerAccess
{
    using Type = reference_audition::ReferenceStartIntent reference_audition::ReferenceComparisonController::*;
    friend Type privateMember (StartOwnerAccess);
};
template struct PrivateAccess<StartOwnerAccess, &reference_audition::ReferenceComparisonController::startOwner>;
struct DisplayedBlindIdAccess
{
    using Type = std::uint64_t KirinHyphaEditor::*;
    friend Type privateMember (DisplayedBlindIdAccess);
};
template struct PrivateAccess<DisplayedBlindIdAccess, &KirinHyphaEditor::displayedBlindId>;
inline juce::MemoryBlock editorSizeState (int version, observatory::Domain domain, int preset,
                                          int width, int height)
{
    juce::XmlElement xml ("KirinHyphaState");
    xml.setAttribute ("display_state_version", version);
    if (version >= 2)
    {
        xml.setAttribute ("observatory_domain", (int) observatory::stateValue (domain));
        xml.setAttribute ("observatory_size", preset);
    }
    if (version >= 3)
    {
        xml.setAttribute ("observatory_width", width);
        xml.setAttribute ("observatory_height", height);
    }
    juce::MemoryBlock bytes;
    juce::AudioProcessor::copyXmlToBinary (xml, bytes);
    return bytes;
}

inline bool savesEditorSize (Processor& processor, int width, int height)
{
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    return xml != nullptr && xml->getIntAttribute ("observatory_width") == width
        && xml->getIntAttribute ("observatory_height") == height;
}

// VERSION BLIND may widen a small editor to 900 x 600. That size is the
// page's, not the user's: it is not saved, leaving the page returns to the size before, and a
// larger editor is never shrunk to 900 x 600. VERSION BLIND starts on the same press that widens.
inline void verifyReferenceRoomSize()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
    require (editor != nullptr && editor->getWidth() == 600, "a new editor opens at 200% before REF");
    auto& domain = editor.get()->*privateMember (EditorDomain {});
    domain = observatory::Domain::reference;
    processor.setObservatoryDomainPreference (observatory::stateValue (domain));
    require ((editor.get()->*privateMember (EnsureReferenceRoom {})) ()
                 && editor->getWidth() == 900 && editor->getHeight() == 600, "the BLIND-specific room helper widens to 900 x 600");
    require (savesEditorSize (processor, 600, 400), "the size the REF page widened to is not saved as the user's");
    (editor.get()->*privateMember (LayoutLocalBlind {})) ();
    for (int update = 0; update < 2; ++update)
    {
        // The production timer refreshes Observatory, not just the Blind layout.
        (editor.get()->*privateMember (RefreshObservatory {})) ();
        require (editor->getWidth() == 900 && editor->getHeight() == 600
                 && savesEditorSize (processor, 600, 400),
                 "REF retains temporary 300% across refreshes without overwriting saved 200%");
    }
    domain = observatory::Domain::level;
    (editor.get()->*privateMember (LayoutLocalBlind {})) ();
    require (editor->getWidth() == 600 && editor->getHeight() == 400, "leaving the REF page returns to the size before");
    require (savesEditorSize (processor, 600, 400), "and the user's size stays saved");

    domain = observatory::Domain::reference;
    processor.setObservatoryDomainPreference (observatory::stateValue (domain));
    require ((editor.get()->*privateMember (EnsureReferenceRoom {})) (), "REF can hold the size again");
    const auto restored = editorSizeState (5, domain, 2, 450, 300);
    processor.setStateInformation (restored.getData(), static_cast<int> (restored.getSize()));
    (editor.get()->*privateMember (RefreshObservatory {})) ();
    require (editor->getWidth() == 450 && editor->getHeight() == 300
             && savesEditorSize (processor, 450, 300), "a different host-restored size still wins while REF holds room");

    editor->setSize (1350, 900);
    require (savesEditorSize (processor, 1350, 900), "a user enlargement is saved");
    domain = observatory::Domain::reference;
    require ((editor.get()->*privateMember (EnsureReferenceRoom {})) () && editor->getWidth() == 1350,
             "a larger editor is not shrunk to 900 x 600");

    // These roles must not request a resize even on a host which keeps its original bounds.
    editor->setSize (600, 400);
    auto& pane = editor.get()->*privateMember (ReferencePane {});
    auto ready = pane.state();
    ready.separateComparisons = ready.checkReady = ready.versionReady = true;
    ready.aAvailable = ready.libraryReceived = true;
    ready.osAccess = os_access::State::ready;
    ready.checkStep = ready.versionStep = reference_ui::SourceStep::ready;
    ready.blindLargeScreen = false;
    pane.setState (ready);
    pane.setVisible (true);
    const auto bounds = editor->getBounds();
    const auto press = [&] (const char* id) {
        auto* button = dynamic_cast<juce::Button*> (pane.findChildWithID (id));
        require (button != nullptr, "the real role control exists");
        button->onClick();
        require (editor->getBounds() == bounds && savesEditorSize (processor, 600, 400),
                 "ordinary Reference role presses keep the host and saved size");
    };
    int cPresses = 0, vPresses = 0;
    pane.onSelectVisualSlot = [] (int) {}; // real controller and PCM are covered by ReferenceListenProduct.
    pane.onSelectC = [&] { ++cPresses; };
    pane.onSelectB = [&] { ++vPresses; };
    press ("reference-c"); press ("reference-b");
    require (cPresses == 1 && vPresses == 1, "each role dispatches a single audition");
    require (static_cast<bool> (pane.onStartBlind), "VERSION BLIND has a start action");
    pane.onStartBlind();
    const auto toast = editor.get()->*privateMember (EditorToast {});
    require (! toast.contains ("Press VERSION BLIND to start"), "VERSION BLIND starts on the press that widens");
    require (editor->getWidth() == 600 && editor->getHeight() == 400 && savesEditorSize (processor, 600, 400),
             "a VERSION BLIND that could not start returns to the size before, unsaved");
    processor.editorBeingDeleted (editor.get());
    editor.reset();
    processor.releaseResources();
}

inline void verifyReferenceHostShrinkNotice()
{
    namespace ref = reference_audition;
    using Intent = ref::ReferenceStartIntent;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    require (processor.setBusesLayout (layout), "Reference host shrink fixture negotiates stereo");
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
    require (editor != nullptr && editor->getWidth() == 600, "host shrink fixture starts at 200%");
    editor->setVisible (true); // Detached component: no native window is opened.
    auto& controller = processor.*privateMember (ReferenceControllerAccess {});
    if (controller == nullptr) (processor.*privateMember (CreateReferenceControllerAccess {})) ();
    require (controller != nullptr, "host shrink fixture uses the real Reference controller");
    auto& owner = controller.get()->*privateMember (StartOwnerAccess {});
    auto& displayed = editor.get()->*privateMember (DisplayedBlindIdAccess {});
    auto& toast = editor.get()->*privateMember (EditorToast {});
    auto& domain = editor.get()->*privateMember (EditorDomain {});
    domain = observatory::Domain::reference;
    processor.setObservatoryDomainPreference (observatory::stateValue (domain));
    processor.setReferenceViewPresented (true, editor.get());

    // Seed a stopped reservation directly to avoid a license, media service or a host project.
    // The editor relayout and controller's real END transaction run unmodified.
    const auto arm = [&] {
        require ((editor.get()->*privateMember (EnsureReferenceRoom {})) (), "host permits initial 300% hold");
        processor.setReferenceViewPresented (true, editor.get());
        const auto epoch = processor.referenceAuditionSnapshot().referenceEditorEpoch;
        displayed = owner.arm ({ epoch, 1, 0, 0, 0 }, true);
        require (displayed != 0 && processor.referenceStartView().phase == Intent::Phase::waiting,
                 "one displayed Version Blind wait is present");
        (editor.get()->*privateMember (LayoutLocalBlind {})) ();
        return displayed;
    };
    auto waiting = arm();
    for (int i = 0; i < 2; ++i)
        (editor.get()->*privateMember (RefreshObservatory {})) ();
    require (processor.referenceStartView().id == waiting && toast.isEmpty()
             && editor->getWidth() == 900, "refresh alone preserves the same wait without a size notice");

    for (const auto size : { juce::Point<int> (899, 600), juce::Point<int> (900, 599),
                             juce::Point<int> (600, 400), juce::Point<int> (300, 200) })
    {
        editor->setSize (size.x, size.y);
        require (processor.referenceStartView().id == waiting && editor->getWidth() == 900
                 && editor->getHeight() == 600 && savesEditorSize (processor, 600, 400),
                 "a transient shrink restores room and preserves the wait and saved size");
        processor.endReferenceBlind (waiting);
        waiting = arm();
    }
    struct RefusingHost final : juce::ComponentListener
    {
        int expansions = 0;
        juce::Point<int> size { 600, 400 };
        void componentMovedOrResized (juce::Component& c, bool, bool resized) override
        {
            if (resized && c.getWidth() >= 900) { ++expansions; c.setSize (size.x, size.y); }
        }
    } host;
    editor->addComponentListener (&host);
    for (const int width : { 600, 450, 375, 300 })
    {
        host.size = { width, width * 2 / 3 };
        editor->setSize (width, width * 2 / 3);
        (editor.get()->*privateMember (LayoutLocalBlind {})) ();
        (editor.get()->*privateMember (LayoutLocalBlind {})) ();
        require (host.expansions == 1, "a host refusing 300% receives only one request per displayed wait");
        const auto current = processor.referenceStartView();
        require (current.id == waiting && current.phase == Intent::Phase::waiting && toast.isEmpty(),
                 "a host shrink neither starts nor cancels the displayed request");
        require (editor->getWidth() == width && editor->getHeight() == width * 2 / 3,
                 "the Blind surface accepts the host size without forcing 300%");
        auto* end = dynamic_cast<juce::Button*> (find (*editor, "version-blind-end"));
        require (end && end->isVisible() && end->isEnabled() && ! end->getLocalBounds().isEmpty(),
                 "the waiting screen keeps a usable END control after each host resize");
        const auto bounds = editor->getLocalArea (end, end->getLocalBounds());
        require (editor->getLocalBounds().contains (bounds)
                 && editor->getComponentAt (bounds.getCentre()) == end,
                 "END fits the host bounds and receives the click above the Reference page");
        if (width == 300) end->onClick();
    }
    require (processor.referenceStartView().id == 0 && toast.isEmpty(), "END cancels the same wait at 100%");

    editor->removeComponentListener (&host);
    const auto ended = arm();
    processor.endReferenceBlind (waiting);
    require (processor.referenceStartView().id == ended && ended != waiting, "late END cannot cancel a new wait");
    processor.endReferenceBlind (ended);
    editor->setSize (600, 400);
    require (processor.referenceStartView().id == 0 && toast.isEmpty(), "END before a later host shrink has no size notice");

    for (const auto size : { juce::Point<int> { 299, 200 }, juce::Point<int> { 300, 199 } })
    {
        arm();
        host.size = size;
        editor->addComponentListener (&host);
        editor->setSize (size.x, size.y);
        editor->removeComponentListener (&host);
        require (processor.referenceStartView().id == 0
                 && toast == "This display cannot fit the Reference controls. Move the window to a larger display.",
                 "a displayed wait ends with a size notice if either minimum is missed");
        toast.clear();
        (editor.get()->*privateMember (LayoutLocalBlind {})) ();
        require (toast.isEmpty(), "a later layout cannot post the same size notice again");
        editor->setSize (600, 400);
    }

    const auto closing = arm();
    editor->setSize (899, 599);
    require (processor.referenceStartView().id == closing, "the wait survives until close");
    processor.editorBeingDeleted (editor.get());
    editor.reset();
    require (processor.referenceStartView().id == 0, "closing the window cancels the same wait");
    processor.releaseResources();
}

inline void verifyEditorSizeRestore()
{
    for (const auto role : { Processor::Role::Post, Processor::Role::Pre })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto processorOwner = std::make_unique<Processor> (role); auto& processor = *processorOwner; // heap: Windows test threads have 1 MB stacks
        hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
        std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
        require (editor != nullptr && editor->getWidth() == 600 && editor->getHeight() == 400,
                 "a new editor opens at 200%");
        require (savesEditorSize (processor, 600, 400), "a new instance saves 200%");

        // The host opens the editor first, then restores a saved 100% on another page.
        auto* view = component<observatory::View> (*editor);
        require (view != nullptr, "the editor shows its Observatory");
        const auto otherPage = view->domain() == observatory::Domain::time ? observatory::Domain::level
                                                                           : observatory::Domain::time;
        const auto bytes = editorSizeState (5, otherPage, 0, 300, 200);
        processor.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
        (editor.get()->*privateMember (RefreshObservatory {})) ();
        require (editor->getWidth() == 300 && editor->getHeight() == 200,
                 "a saved 100% wins over the open 200% editor");
        require (savesEditorSize (processor, 300, 200), "and is saved again as 100%");
        processor.editorBeingDeleted (editor.get());
        editor.reset();
        processor.releaseResources();
    }

    struct Restored { int version, preset, width, height, openWidth, openHeight; const char* what; };
    for (const auto& state : { Restored { 1, 0, 0, 0, 600, 400, "a state with no size opens at 200%" },
                               Restored { 2, 0, 0, 0, 300, 200, "a preset-only state keeps its 100%" },
                               Restored { 5, 3, 654, 436, 654, 436, "a free size comes back as saved" } })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        Processor processor (Processor::Role::Post);
        const auto bytes = editorSizeState (state.version, observatory::Domain::level, state.preset,
                                            state.width, state.height);
        processor.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
        hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
        std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
        require (editor != nullptr && editor->getWidth() == state.openWidth
                     && editor->getHeight() == state.openHeight, state.what);
        processor.editorBeingDeleted (editor.get());
        editor.reset();
        processor.releaseResources();
    }

    // Local Blind holds the editor at 900 x 600 without saving it. Closing it returns to the size
    // before, unless the host restored a state meanwhile: the restored size wins, even 300%.
    struct BlindRestore { int width, height, closedWidth, closedHeight; const char* what; };
    for (const auto& blind : { BlindRestore { 0, 0, 600, 400, "Blind returns to the size before it" },
                               BlindRestore { 300, 200, 300, 200, "a 100% restored during Blind wins" },
                               BlindRestore { 900, 600, 900, 600, "a 300% restored during Blind wins" } })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        Processor processor (Processor::Role::Post);
        hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
        std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
        require (editor != nullptr && editor->getWidth() == 600, "a new editor opens at 200% before Blind");
        auto& blindOpen = editor.get()->*privateMember (LocalBlindOpen {});
        blindOpen = true;
        (editor.get()->*privateMember (LayoutLocalBlind {})) ();
        require (editor->getWidth() == 900 && editor->getHeight() == 600, "Blind holds the editor at 900 x 600");
        require (savesEditorSize (processor, 600, 400), "the size Blind holds is not saved as the user's");
        if (blind.width != 0)
        {
            const auto bytes = editorSizeState (5, observatory::Domain::level, 0, blind.width, blind.height);
            processor.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
        }
        blindOpen = false; // the order closing Blind takes: return, relayout, refresh
        (editor.get()->*privateMember (ReturnFromLocalBlind {})) ();
        editor->resized();
        (editor.get()->*privateMember (RefreshObservatory {})) ();
        require (editor->getWidth() == blind.closedWidth && editor->getHeight() == blind.closedHeight, blind.what);
        require (savesEditorSize (processor, blind.closedWidth, blind.closedHeight), blind.what);
        processor.editorBeingDeleted (editor.get());
        editor.reset();
        processor.releaseResources();
    }
    verifyReferenceRoomSize();
    verifyReferenceHostShrinkNotice();
}
}

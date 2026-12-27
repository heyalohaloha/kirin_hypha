#pragma once
// 初めて Hypha を入れた人が見る絵を、出荷の editor と processor で描き出す（Kirin OS・PRE・保存した設定は無く、
// DAW は止まっている）。合否は判定せず、絵と画面の字の一覧を残すだけ。`--first-run-screens <folder>`。
#include <chrono>
#include <thread>
#include "EditorEntryReachability.h"
#include "LiveTimingFixtureAccess.h"
#include "../src/HyphaReferenceComponent.h"
#include "../src/HyphaReferenceRuntimeStatus.h"

namespace hypha::tests::editor_product
{
struct LayoutReference
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type privateMember (LayoutReference);
};
struct ReferenceViewOf
{
    using Type = hypha::reference_ui::Component KirinHyphaEditor::*;
    friend Type privateMember (ReferenceViewOf);
};
struct EditorTick
{
    using Type = void (KirinHyphaEditor::*)();
    friend Type privateMember (EditorTick);
};
template struct PrivateAccess<EditorTick, &KirinHyphaEditor::timerCallback>;
template struct PrivateAccess<LayoutReference, &KirinHyphaEditor::layoutReferenceAudition>;
template struct PrivateAccess<ReferenceViewOf, &KirinHyphaEditor::referenceView>;
}

namespace hypha::tests::first_run
{
namespace ep = hypha::tests::editor_product;
using Processor = ep::Processor;
using Domain = hypha::observatory::Domain;

#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY && (defined (__APPLE__) || defined (_WIN32))
// installer が置く APP の補助がある、待ちの状態。試験の processor には本物を置けないので口だけ置く。
struct IdleHelper final : hypha::app_compare::PostHelperProcessorPort
{
    bool authenticatedProduct() const noexcept override { return true; }
    hypha::app_compare::PostAppRequestResult request (hypha::app_compare::PostAppAction) noexcept override
    { return hypha::app_compare::PostAppRequestResult::accepted; }
    hypha::app_compare::PostAppSnapshot snapshot() const noexcept override
    {
        hypha::app_compare::PostAppSnapshot state;
        state.phase = hypha::app_compare::PostAppSnapshot::Phase::idle;
        return state;
    }
};
inline void installHelper (ep::Processor& processor) { LiveTimingFixtureAccess::appPort (processor, std::make_unique<IdleHelper>()); }
#else
inline void installHelper (ep::Processor&) {}
#endif

inline void save (juce::Component& target, const juce::File& folder, const juce::String& name)
{
    const auto image = target.createComponentSnapshot (target.getLocalBounds());
    const auto file = folder.getChildFile (name + ".png");
    file.deleteFile();
    juce::FileOutputStream out (file);
    ep::require (out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out), "first-run png");
}

inline void write (const juce::File& file, const juce::String& text)
{
    file.deleteFile();
    juce::FileOutputStream out (file);
    ep::require (out.openedOk() && out.writeText (text, false, false, "\n"), "first-run list");
}

// 画面に出ている字（釦・札・説明）と押せるかを書き出す。
inline void words (juce::Component& root, juce::Component& part, juce::String& out, const juce::String& screen)
{
    if (! part.isVisible() || part.getWidth() <= 0 || part.getHeight() <= 0) return;
    juce::String text, tip;
    if (auto* button = dynamic_cast<juce::Button*> (&part)) text = button->getButtonText();
    else if (auto* label = dynamic_cast<juce::Label*> (&part)) text = label->getText();
    else if (auto* box = dynamic_cast<juce::ComboBox*> (&part)) text = box->getText();
    if (auto* client = dynamic_cast<juce::TooltipClient*> (&part)) tip = client->getTooltip();
    if (text.isNotEmpty() || part.getDescription().isNotEmpty())
    {
        const auto area = root.getLocalArea (&part, part.getLocalBounds());
        out << screen << '\t' << part.getComponentID() << '\t' << hypha::i18n::tr (text).replace ("\n", " ")
            << '\t' << (part.isEnabled() ? "on" : "off") << '\t' << area.toString()
            << '\t' << tip.replace ("\n", " ") << '\t' << part.getDescription().replace ("\n", " ") << '\n';
    }
    for (auto* child : part.getChildren()) words (root, *child, out, screen);
}

inline juce::Button* buttonNamed (juce::Component& root, const juce::String& text)
{
    if (auto* button = dynamic_cast<juce::Button*> (&root); button && button->isVisible() && button->getButtonText() == text)
        return button;
    for (auto* child : root.getChildren())
        if (child->isVisible())
            if (auto* found = buttonNamed (*child, text)) return found;
    return nullptr;
}

inline void menuText (const juce::PopupMenu& menu, juce::String& out, const juce::String& prefix)
{
    for (juce::PopupMenu::MenuItemIterator item (menu); item.next();)
    {
        const auto& row = item.getItem();
        if (row.isSeparator) continue;
        out << prefix << hypha::i18n::tr (row.text) << '\t' << (row.isEnabled ? "on" : "off")
            << (row.isSectionHeader ? "\theader" : "") << '\n';
        if (row.subMenu != nullptr) menuText (*row.subMenu, out, prefix + "  ");
    }
}

struct Shot
{
    Processor& processor;
    KirinHyphaEditor& editor;
    juce::File folder;
    juce::String suffix, listed;
    juce::AudioBuffer<float> buffer { 2, 960 };
    juce::MidiBuffer midi;

    void refresh (int rounds = 4)
    {
        auto due = std::chrono::steady_clock::now();
        for (int i = 0; i < rounds; ++i)
        {
            buffer.clear();
            processor.processBlock (buffer, midi);
            due += std::chrono::microseconds (20000); // the audio time of one block
            std::this_thread::sleep_until (due);
            (editor.*privateMember (ep::UpdatePost {}))();
        }
    }
    // MEASURE の状態の字は editor の定期の更新で入る（製品では画面の timer が呼ぶ）。
    void tick()
    {
        for (int i = 0; i < 3; ++i)
        {
            (editor.*privateMember (ep::EditorTick {}))();
            refresh (1);
        }
    }
    void take (const juce::String& screen)
    {
        save (editor, folder, screen + suffix);
        words (editor, editor, listed, screen + suffix);
    }
};

// REFERENCE に Kirin OS の状態を差し込んで描く（Kirin OS のある人の画面。音の段は動かさない）。
inline hypha::reference_ui::State osState (const juce::String& kind)
{
    using namespace hypha::reference_ui;
    State state;
    state.separateComparisons = true;
    state.libraryReceived = kind != "receiving";
    state.osOnline = true;
    state.osAccess = kind == "ready" ? os_access::State::ready : os_access::State::connectedUnprepared;
    state.comparisonSlot = 2;
    state.aAvailable = true;
    state.transportPlaying = true;
    state.playbackWait = PlaybackWait::unknown;
    if (kind == "closed") // 権利はあるが Kirin OS が起きていない
    {
        state.libraryReceived = state.osOnline = false;
        state.osAccess = os_access::State::ownedDisconnected;
        return state;
    }
    if (kind == "receiving") return state;
    state.presets = { { "set", "Reference" } };
    state.presetId = "set";
    state.checks = { { "check", juce::String::fromUTF8 (u8"低域") } };
    state.checkId = "check";
    state.checkLabel = state.checks.front().label;
    state.candidateName = "Reference";
    if (kind == "ready")
    {
        state.checkStep = SourceStep::ready;
        state.checkReady = true;
        state.status = "READY / A REMAINS LIVE";
        return state;
    }
    state.checkGuideRequested = true;
    state.checkStep = kind == "missing" ? SourceStep::sourceUnavailable : SourceStep::preparing;
    state.action = { ActionKind::openReference, {} };
    state.actionText = "OPEN REFERENCE";
    state.status = kind == "missing" ? "SOURCE UNAVAILABLE / CHECK THE SOURCE IN KIRIN OS" : "VERIFYING SOURCE";
    if (kind == "noreply")
        state.preparationOverdue = "No news about this song from Kirin OS / Press OPEN REFERENCE and check the song.";
    return state;
}

inline void everyScreen (const juce::File& folder, juce::String& listed, juce::String& menus,
                         int width, int height, hypha::i18n::Language language)
{
    const hypha::i18n::ScopedLanguage shown (language);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto owner = std::make_unique<Processor> (Processor::Role::Post);
    auto& processor = *owner;
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960); installHelper (processor);
    std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
    ep::require (editor != nullptr, "first-run editor opens");
    editor->setVisible (true);
    (editor.get()->*privateMember (ep::SyncLanguage {})) (true);
    auto* view = ep::component<hypha::observatory::View> (*editor);
    ep::require (view != nullptr, "first-run view");
    Shot shot { processor, *editor, folder,
                "-" + juce::String (width) + (language == hypha::i18n::Language::japanese ? "-ja" : "-en"), {} };
    editor->setSize (width, height);
    shot.refresh();
    const auto go = [&] (Domain domain)
    {
        view->onDomainChange (domain);
        editor->setSize (width, height);
        shot.refresh();
    };
    go (Domain::level); shot.take ("01-level");
    go (Domain::time); shot.take ("02-time");
    go (Domain::frequency); shot.take ("03-freq");
    go (Domain::space); shot.take ("04-space");
    view->onDomainChange (Domain::measure);
    shot.tick();
    shot.take ("05-measure-auto");
    for (const auto* page : { "SIGNAL", "SOUND" })
        if (auto* button = buttonNamed (*editor, page); button != nullptr && button->onClick)
        {
            button->setToggleState (true, juce::dontSendNotification); // onClick は選ばれた釦を読む
            button->onClick();
            shot.tick();
            shot.take (juce::String ("05-measure-") + juce::String (page).toLowerCase());
        }
    if (auto* button = buttonNamed (*editor, "AUTO"); button != nullptr && button->onClick)
    { button->setToggleState (true, juce::dontSendNotification); button->onClick(); }
    go (Domain::reference); shot.take ("06-reference-newcomer");
    auto& license = processor.*privateMember (ep::EntryLicense {});
    const auto previous = license.exchange (0);
    shot.refresh();
    auto& reference = editor.get()->*privateMember (ep::ReferenceViewOf {});
    for (const auto* kind : { "closed", "receiving", "noreply", "missing", "ready" })
    {
        // APP の列の DAW の灯は心拍で変わる。前後の絵を同じ条件（心拍が切れた後）にそろえる。
        juce::Thread::sleep (600);
        reference.setState (osState (kind));
        (editor.get()->*privateMember (ep::LayoutReference {}))();
        shot.take (juce::String (kind) == "closed" ? juce::String ("06-reference-os-closed") : juce::String ("07-reference-") + kind);
    }
    license.store (previous);
    go (Domain::level);
    if (auto* vu = dynamic_cast<juce::Button*> (ep::find (*editor, "observatory-hybrid-vu")); vu != nullptr && vu->onClick)
    {
        vu->onClick();
        shot.refresh();
        shot.take ("08-vu");
        if (vu->onClick) vu->onClick();
        shot.refresh();
    }
    if (language == hypha::i18n::Language::japanese || width == 900)
    {
        menus << "## menu" << shot.suffix << '\n';
        menuText ((editor.get()->*privateMember (ep::OperationsMenuOf {})) (KirinHyphaProcessorBase::DeviceBufferMenu {}), menus, "");
        menus << "## information" << shot.suffix << '\n';
        menuText ((editor.get()->*privateMember (ep::InformationMenuOf {})) (), menus, "");
    }
    listed << shot.listed;
    processor.editorBeingDeleted (editor.get());
    editor.reset();
    processor.releaseResources();
}

inline int run (const juce::File& folder)
{
    ep::require (folder.createDirectory().wasOk(), "first-run folder");
    juce::String listed, menus;
    for (const auto language : { hypha::i18n::Language::japanese, hypha::i18n::Language::english })
        for (const auto& size : { std::pair<int, int> { 300, 200 }, std::pair<int, int> { 900, 600 } })
            everyScreen (folder, listed, menus, size.first, size.second, language);
    write (folder.getChildFile ("words.tsv"), listed);
    write (folder.getChildFile ("menus.tsv"), menus);
    std::cout << "First-run screens: written " << folder.findChildFiles (juce::File::findFiles, false, "*.png").size() << std::endl;
    return 0;
}
}

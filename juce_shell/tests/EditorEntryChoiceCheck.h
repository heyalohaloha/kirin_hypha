#pragma once
// REFERENCE の入口（HyphaReferenceEntryChoice.h）を出荷の editor で確かめる。`--reference-entry-only`。
#include "FirstRunScreens.h"

namespace hypha::tests::editor_product
{
struct AccessViewOf
{
    using Type = hypha::reference_ui::AccessPanel KirinHyphaEditor::*;
    friend Type privateMember (AccessViewOf);
};
struct AppEntryOf
{
    using Type = hypha::reference_ui::AppEntry KirinHyphaEditor::*;
    friend Type privateMember (AppEntryOf);
};
struct EntryKeysOf
{
    using Type = hypha::KeysPanel KirinHyphaEditor::*;
    friend Type privateMember (EntryKeysOf);
};
struct EntryPopupOf
{
    using Type = hypha::live_compare_ui::MatchChoicePopup KirinHyphaEditor::*;
    friend Type privateMember (EntryPopupOf);
};
template struct PrivateAccess<EntryKeysOf, &KirinHyphaEditor::keysPanel>;
template struct PrivateAccess<EntryPopupOf, &KirinHyphaEditor::matchChoicePopup>;
template struct PrivateAccess<AccessViewOf, &KirinHyphaEditor::referenceAccessView>;
#if defined (KIRIN_HYPHA_APP_REF_TRIAL)
template struct PrivateAccess<AppEntryOf, &KirinHyphaEditor::referenceAppEntry>;
#endif
}

namespace hypha::tests::entry_choice
{
namespace ep = hypha::tests::editor_product;
namespace fr = hypha::tests::first_run;

inline int run()
{
   #if ! defined (KIRIN_HYPHA_APP_REF_TRIAL)
    std::cout << "Reference entry: SKIP (no APP in this build)\n";
    return 0;
   #else
    using Action = hypha::app_compare::PostAppAction;
    int checks = 0;
    const auto expect = [&checks] (bool ok, const char* what) { ep::require (ok, what); ++checks; };
    for (const auto language : { hypha::i18n::Language::english, hypha::i18n::Language::japanese })
    {
        const hypha::i18n::ScopedLanguage shown (language);
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto owner = std::make_unique<ep::Processor> (ep::Processor::Role::Post);
        auto& processor = *owner;
        hypha::tests::prepareFixtureProcessor (processor, 48'000, 960); fr::installHelper (processor);
        std::unique_ptr<KirinHyphaEditor> editor (dynamic_cast<KirinHyphaEditor*> (processor.createEditorIfNeeded()));
        expect (editor != nullptr, "editor opens");
        editor->setVisible (true);
        (editor.get()->*privateMember (ep::SyncLanguage {})) (true);
        auto* view = ep::component<hypha::observatory::View> (*editor);
        expect (view != nullptr, "view");
        fr::Shot shot { processor, *editor, {}, {}, {} };
        view->onDomainChange (hypha::observatory::Domain::reference);
        auto& entry = editor.get()->*privateMember (ep::AppEntryOf {});
        auto& access = editor.get()->*privateMember (ep::AccessViewOf {});
        auto& reference = editor.get()->*privateMember (ep::ReferenceViewOf {});
        const auto layout = [&] { (editor.get()->*privateMember (ep::LayoutReference {}))(); };
        int chosen = 0, about = 0, opened = 0;
        entry.request = [&] (Action action) { expect (action == Action::choose, "App audio asks for the app list"); ++chosen; };
        access.onAbout = [&] { ++about; };
        reference.onAction = [&] { ++opened; };
        const auto shownButton = [&] (const char* id) -> juce::Button*
        {
            auto* button = dynamic_cast<juce::Button*> (ep::find (*editor, id));
            for (auto* part = static_cast<juce::Component*> (button); part != nullptr && part != editor.get();
                 part = part->getParentComponent())
                if (! part->isVisible()) return nullptr;
            return button;
        };
        const auto doors = [&] (int width, int height)
        {
            for (const auto* id : { "reference-entry-app", "reference-entry-song" })
            {
                auto* door = shownButton (id);
                expect (door != nullptr, "both doors are shown");
                const auto area = editor->getLocalArea (door, door->getLocalBounds());
                if (area.getHeight() < 28 || area.getWidth() < 90)
                    std::cerr << width << "x" << height << ' ' << id << ' ' << area.toString() << " choice="
                              << ep::find (*editor, "reference-entry-choice")->getBounds().toString() << '\n';
                expect (area.getHeight() >= 28 && area.getWidth() >= 90, "a door is large enough to press");
                expect (editor->getLocalBounds().contains (area), "a door is inside the editor");
                auto* hit = editor->getComponentAt (area.getCentre());
                if (hit != door)
                    std::cerr << width << "x" << height << ' ' << id << " is covered by "
                              << (hit != nullptr ? hit->getComponentID() : juce::String ("nothing")) << '\n';
                expect (hit == door, "a press reaches the door");
            }
        };
        const auto hidden = [&] { return shownButton ("reference-entry-app") == nullptr && shownButton ("reference-entry-song") == nullptr; };
        for (const auto& size : { std::pair<int, int> { 300, 200 }, std::pair<int, int> { 375, 250 }, std::pair<int, int> { 450, 300 },
                                  std::pair<int, int> { 600, 400 }, std::pair<int, int> { 900, 600 } })
        {
            editor->setSize (size.first, size.second);
            shot.refresh();
            doors (size.first, size.second);  // 初めての人（利用の権利なし）
            shownButton ("reference-entry-app")->onClick();
            shownButton ("reference-entry-song")->onClick();
        }
        expect (chosen == 5 && about == 5 && opened == 0, "newcomer: app list and About Kirin OS");
        // 手前の順（下から：入口の面 < MATCH の選択 < KEYS の一覧）。更新を重ねても変わらない。
        auto& keys = editor.get()->*privateMember (ep::EntryKeysOf {});
        auto& popup = editor.get()->*privateMember (ep::EntryPopupOf {});
        const auto tick = [&] { shot.refresh(); layout(); };
        const auto doorHit = [&]
        {
            auto* door = shownButton ("reference-entry-song");
            return editor->getComponentAt (editor->getLocalArea (door, door->getLocalBounds()).getCentre());
        };
        const auto pressF = [&]
        {
            const bool used = editor->keyPressed (juce::KeyPress ('F', juce::ModifierKeys(), 'f'));
            editor->keyStateChanged (false); // the key is up again
            return used;
        };
        editor->addToDesktop (0); // the window's keys are read only while it shows
        expect (pressF() && keys.isVisible(), "F opens KEYS");
        for (int n = 0; n < 2; ++n)
        {
            tick();
            expect (doorHit() == &keys || keys.isParentOf (doorHit()), "KEYS stays in front of the entry");
        }
        pressF();
        expect (! keys.isVisible(), "F closes KEYS");
        auto& entryChoice = *ep::find (*editor, "reference-entry-choice");
        auto& root = *entryChoice.getParentComponent();
        const auto depth = [&root] (juce::Component& part) { return root.getIndexOfChildComponent (&part); };
        const auto openPopup = [&]
        {
            popup.open (root, { 400, 500, 40, 20 }, {}, "Apply MATCH: PRE +1.0 dB", {},
                        hypha::presentation::forEditor (900, 600), [] (int) {});
        };
        openPopup();
        for (int n = 0; n < 2; ++n)
        {
            tick();
            expect (popup.isVisible() && depth (popup) > depth (entryChoice), "the MATCH choice stays above the entry");
        }
        pressF();
        openPopup(); // opened later than the list: the list still wins
        tick();
        expect (depth (keys) > depth (popup) && depth (popup) > depth (entryChoice), "KEYS is the frontmost");
        pressF();
        popup.close();

        // 覆った部品は更新の後も隠れたままで、入口の面の焦点は更新で外れない。
        auto* door = shownButton ("reference-entry-app");
        door->grabKeyboardFocus();
        expect (door->hasKeyboardFocus (false), "a door takes the focus");
        for (int n = 0; n < 2; ++n) tick();
        expect (door->hasKeyboardFocus (false), "a refresh keeps the focus on the door");
        for (auto* child : reference.getChildren())
            expect (! child->isShowing() || ! editor->getLocalArea (child, child->getLocalBounds())
                        .intersects (editor->getLocalArea (&entryChoice, entryChoice.getLocalBounds())),
                    "nothing under the entry stays visible");
        editor->removeFromDesktop();

        shownButton ("reference-entry-owner")->onClick();
        layout();
        expect (hidden() && access.showingOwnerHelp(), "ALREADY OWN IT? keeps its own help page");
        expect (shownButton ("reference-access-recheck") != nullptr, "the license recheck stays reachable");
        shownButton ("reference-access-owner")->onClick();  // BACK
        shot.refresh();
        doors (900, 600);

        auto& license = processor.*privateMember (ep::EntryLicense {});
        const auto previous = license.exchange (0);
        shot.refresh();
        doors (900, 600);  // 権利あり・Kirin OS から何も届いていない
        for (const auto* kind : { "noreply", "missing" })
            for (const auto& size : { std::pair<int, int> { 300, 200 }, std::pair<int, int> { 450, 300 }, std::pair<int, int> { 900, 600 } })
            {
                editor->setSize (size.first, size.second);
                reference.setState (fr::osState (kind));
                layout();
                auto* open = shownButton ("reference-entry-song");
                expect (open != nullptr && shownButton ("reference-entry-app") == nullptr,
                        "a chosen song with a problem shows one button, not the two doors");
                const auto area = editor->getLocalArea (open, open->getLocalBounds());
                if (area.getHeight() < 28 || editor->getComponentAt (area.getCentre()) != open)
                    std::cerr << size.first << ' ' << kind << ' ' << area.toString() << " choice="
                              << ep::find (*editor, "reference-entry-choice")->getBounds().toString() << '\n';
                expect (area.getHeight() >= 28 && editor->getComponentAt (area.getCentre()) == open,
                        "OPEN REFERENCE is large enough and reachable");
                expect (open->getName() == "OPEN REFERENCE", "the button says what it does");
                expect (shownButton ("reference-app-app") != nullptr, "the APP rail stays as the way out");
                const auto before = opened;
                open->onClick();
                expect (opened == before + 1, "it is the OPEN REFERENCE action");
                expect (shownButton ("reference-action") == nullptr, "the old action is not repeated");
                expect (open->getTooltip().isNotEmpty(), "what happened stays readable");
            }
        for (const auto& size : { std::pair<int, int> { 300, 200 }, std::pair<int, int> { 450, 300 }, std::pair<int, int> { 900, 600 } })
        {
            editor->setSize (size.first, size.second);
            reference.setState (fr::osState ("closed"));
            layout();
            doors (size.first, size.second);
            auto* song = shownButton ("reference-entry-song");
            auto* app = shownButton ("reference-entry-app");
            expect (song->getWidth() * song->getHeight() > app->getWidth() * app->getHeight(),
                    "Kirin OS not running: its door is the main one");
        }
        for (const auto& size : { std::pair<int, int> { 300, 200 }, std::pair<int, int> { 900, 600 } })
        {
            editor->setSize (size.first, size.second);
            reference.setState (fr::osState ("ready"));
            layout();
            expect (hidden(), "a usable song keeps the current screen");
        }
        processor.setMeterContextPreference (hypha::meter_context::MeterContext::trackStem);
        editor->setSize (900, 600);
        shot.refresh();
        reference.setState (fr::osState ("closed"));
        layout();
        auto* app = shownButton ("reference-entry-app");
        expect (app != nullptr && ! app->isEnabled() && app->getDescription() == hypha::i18n::tr ("APP works in 2MIX / Choose 2MIX above"),
                "TRACK/STEM: App audio says why it cannot be pressed");
        expect (shownButton ("reference-entry-song") != nullptr && shownButton ("reference-entry-song")->isEnabled(),
                "TRACK/STEM: the Kirin OS door stays");
        processor.setMeterContextPreference (hypha::meter_context::MeterContext::twoMix);
        license.store (previous);
        view->onDomainChange (hypha::observatory::Domain::level);
        shot.refresh();
        expect (hidden(), "the doors stay on REFERENCE");
        processor.editorBeingDeleted (editor.get());
        editor.reset();
        processor.releaseResources();
    }
    std::cout << "Reference entry: PASS checks=" << checks << std::endl;
    return 0;
   #endif
}
}

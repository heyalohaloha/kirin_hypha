#pragma once
// 2026-12-25：押した操作が断られた・始まらなかった時は、その理由を部品の説明より先に 6 秒見せる
// （PluginEditorHelpLine.cpp）。実機（Windows の Cubase）で、B の釦にポインターを置いたままだと足元の理由が
// 説明の行の下に隠れた。
#include "EditorProductChecks.h"
#include "../src/HyphaHelpLineBar.h"
#include "../src/HyphaReferenceComponent.h"

namespace hypha::tests::editor_product
{
template <class Tag, typename Tag::Type Member> struct RefusalAccess
{
    friend typename Tag::Type refusalMember (Tag) { return Member; }
};
#define KIRIN_REFUSAL_ACCESS(Tag, Member, ...)                                    \
    struct Tag { using Type = __VA_ARGS__; friend Type refusalMember (Tag); };      \
    template struct RefusalAccess<Tag, &KirinHyphaEditor::Member>
KIRIN_REFUSAL_ACCESS (RefuseAction, showActionRefusal, void (KirinHyphaEditor::*) (const juce::String&));
KIRIN_REFUSAL_ACCESS (RefusalUntil, refusalUntil, double KirinHyphaEditor::*);
KIRIN_REFUSAL_ACCESS (ToastUntil, toastUntil, double KirinHyphaEditor::*);
KIRIN_REFUSAL_ACCESS (FollowAudition, followAuditionRefusal, void (KirinHyphaEditor::*) (std::uint64_t));
KIRIN_REFUSAL_ACCESS (Followup, showFollowupNotice, bool (KirinHyphaEditor::*) (const juce::String&));
KIRIN_REFUSAL_ACCESS (SayWaiting, sayNoticeAfterRefusal, void (KirinHyphaEditor::*) (double));
KIRIN_REFUSAL_ACCESS (ToastText, toastText, juce::String KirinHyphaEditor::*);
KIRIN_REFUSAL_ACCESS (ComparisonKey, performComparisonShortcut,
                      void (KirinHyphaEditor::*) (hypha::shortcuts::Command));
#undef KIRIN_REFUSAL_ACCESS

inline void verifyReferenceRefusal();

// 本体の中で、指すと説明が出る点（場所は面ごとに違うので探す）。
inline juce::Point<int> helpPoint (KirinHyphaEditor& editor, observatory::View& view)
{
    const auto body = view.bodyBounds();
    for (int y = body.getY() + 4; y < body.getBottom(); y += 12)
        for (int x = body.getX() + 4; x < body.getRight(); x += 24)
            if (const auto at = editor.getLocalPoint (&view, juce::Point<int> { x, y }); editor.helpLineAt (at).text.isNotEmpty())
                return at;
    return {};
}

inline void verifyActionRefusal (const juce::File& previews)
{
    using observatory::Domain;
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes() * 0.001; };
    for (const auto role : { Processor::Role::Post, Processor::Role::Pre })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto owner = std::make_unique<Processor> (role);
        auto& processor = *owner;
        hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
        std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorIfNeeded());
        auto* editor = dynamic_cast<KirinHyphaEditor*> (base.get());
        auto* view = editor != nullptr ? component<observatory::View> (*editor) : nullptr;
        require (editor != nullptr && view != nullptr, "the shipping editor opens for the refusal check");
        editor->setVisible (true);
        editor->setSize (900, 600);
        view->onDomainChange (Domain::level);
        editor->createComponentSnapshot (editor->getLocalBounds());
        const auto body = helpPoint (*editor, *view);
        const auto help = editor->helpLineAt (body).text;
        require (help.isNotEmpty(), "something in the body has help before any refusal");
        const juce::String reason ("MATCH first");
        (editor->*refusalMember (RefuseAction {})) (reason);
        require (view->feedback() == reason, "the refusal is told in the footer");
        require (editor->helpLineAt (body).text.isEmpty() && editor->helpLineAt (body).mark.isEmpty(),
                 "the help of what is pointed at does not cover the reason");
        for (auto* child : view->getChildren())
            if (child->isVisible() && dynamic_cast<juce::Button*> (child) != nullptr
                && child != &view->feedbackDetailsAnchor())
                require (editor->helpLineAt (editor->getLocalPoint (child, child->getLocalBounds().getCentre())).text.isEmpty(),
                         "nor does the help of a button");
        const auto left = editor->*refusalMember (ToastUntil {}) - now();
        require (left > 5.0 && left <= 6.0, "the reason stays for six seconds");
        require (! (editor->*refusalMember (Followup {})) ("AUTO off") && view->feedback() == reason,
                 "a notice Hypha makes by itself does not replace the reason");
        editor->*refusalMember (RefusalUntil {}) = now() - 0.01;
        require (editor->helpLineAt (body).text == help, "after six seconds the help comes back");
        (editor->*refusalMember (SayWaiting {})) (now());
        require (editor->*refusalMember (ToastText {}) == juce::String ("AUTO off"), "the waiting notice is said afterwards");
        if (role == Processor::Role::Post)
        {
            // A key that cannot do its job is held like a button's refusal.
            (editor->*refusalMember (ComparisonKey {})) (hypha::shortcuts::Command::previousCue);
            require (editor->*refusalMember (RefusalUntil {}) > now() + 5.0, "a refused key keeps its reason");
            editor->*refusalMember (RefusalUntil {}) = now() - 0.01;
        }
        if (role == Processor::Role::Post)
        {
            // A/B pressed with nothing to compare: the pointer is still on the button that was pressed.
            auto& button = view->candidateAnchor();
            const auto at = editor->getLocalPoint (&button, button.getLocalBounds().getCentre());
            view->onCandidateCompare();
            require (view->feedback().isNotEmpty() && editor->helpLineAt (at).text.isEmpty(),
                     "A/B that cannot start says why over its own help");
            juce::PopupMenu::dismissAllActiveMenus();
            editor->*refusalMember (RefusalUntil {}) = now() - 0.01;
        }
        for (const auto size : { std::array<int, 2> { 900, 600 }, std::array<int, 2> { 300, 200 } })
        {
            if (role != Processor::Role::Post) break;
            const i18n::ScopedLanguage locale (i18n::Language::japanese);
            (editor->*privateMember (SyncLanguage {})) (true);
            editor->setSize (size[0], size[1]);
            (editor->*refusalMember (RefuseAction {})) (reason);
            const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_REFUSAL_DIR", {});
            if (directory.isNotEmpty())
            {
                const auto file = juce::File (directory).getChildFile ("refusal-" + juce::String (size[0]) + ".png");
                file.deleteFile();
                auto output = file.createOutputStream();
                const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
                require (output && juce::PNGImageFormat().writeImageToStream (image, *output), "refusal preview");
            }
        }
        processor.editorBeingDeleted (editor);
        base.reset();
        processor.releaseResources();
    }
    juce::ignoreUnused (previews);
    verifyReferenceRefusal();
}

// REF：役の釦を押して始まらない時と、後で停止と分かる時。
inline void verifyReferenceRefusal()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto owner = std::make_unique<Processor> (Processor::Role::Post);
    auto& processor = *owner;
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorIfNeeded());
    auto* editor = dynamic_cast<KirinHyphaEditor*> (base.get());
    auto* view = editor != nullptr ? component<observatory::View> (*editor) : nullptr;
    auto* panel = editor != nullptr ? component<reference_ui::Component> (*editor) : nullptr;
    require (view != nullptr && panel != nullptr, "the shipping editor has its REF panel");
    editor->setVisible (true);
    editor->setSize (900, 600);
    view->onDomainChange (observatory::Domain::level);
    editor->createComponentSnapshot (editor->getLocalBounds());
    const auto body = helpPoint (*editor, *view);
    for (const auto* press : { &panel->onSelectB, &panel->onSelectC })
    {
        (*press)();
        require (view->feedback().isNotEmpty() && editor->helpLineAt (body).text.isEmpty(),
                 "a role that cannot start says why over the help");
    }
    panel->onSelectA();
    require (view->feedback().isEmpty() && editor->helpLineAt (body).text.isNotEmpty(),
             "the next role press replaces the old reason with its own result");

    reference_ui::State state = panel->state();
    state.pendingAudition.slot = 3;
    state.pendingAudition.stage = reference_audition::PendingAuditionView::Stage::sourceLevelUnavailable;
    panel->setState (state);
    (editor->*refusalMember (FollowAudition {})) (7);
    require (editor->helpLineAt (body).text.isEmpty(), "a role that stopped later also says why");
    editor->*refusalMember (RefusalUntil {}) = 0.0;
    (editor->*refusalMember (FollowAudition {})) (7);
    require (editor->helpLineAt (body).text.isNotEmpty(), "the same stopped press does not hold the help again");
    processor.editorBeingDeleted (editor);
    base.reset();
    processor.releaseResources();
}
}

#pragma once
#include <cstdint>

namespace hypha::tests::watch_linked_product
{
enum class VisibilityPath { pollHidden, destroy, sameTurn };

template<class Editor, class Processor, class View, class Actual, class Id, class HiddenTick, class ShowingTick, class Require>
void verifyBorrowedWindowRetirement (VisibilityPath path, Editor& editor, Processor& processor,
                                    View base, View time, View pending, std::uint64_t ticket, Actual actual, Id id,
                                    HiddenTick hiddenTick, ShowingTick showingTick, Require require)
{
    const auto oldId = id();
    const auto authority = processor.restoreOrPairTicket();
    const auto generation = processor.watchViewEngineGeneration();
    require (oldId != 0 && actual() == time && pending != time && pending != base && generation != 0, "borrowed TIME and the original window are real");
    if (path == VisibilityPath::destroy)
    {
        editor.reset();
        require (!processor.confirmWatchViewRequest (oldId, ticket, authority, generation, pending),
                 "destruction retires the old ticket before recreating the editor");
        editor.reset (dynamic_cast<typename Editor::element_type*> (processor.createEditor()));
        require (editor != nullptr, "the same synthetic processor recreates its editor");
    }
    else
    {
        // This is intentionally one message turn: do not pump the loop or call a hidden tick in the fast branch.
        editor->setVisible (false);
        if (path == VisibilityPath::pollHidden) hiddenTick();
    }
    editor->setVisible (true);
    if (path == VisibilityPath::sameTurn)
        require (actual() == base && id() == 0, "rapid hide/show without a hidden tick must restore the saved view and retire its ID");
    else
        require (actual() == base && id() == 0, "ordinary hide or destruction restores the saved view and retires its ID");
    showingTick();
    const auto newId = id();
    require (actual() == base && newId != 0 && newId != oldId, "reopened editor starts on the saved view with a fresh ID");
    require (!processor.confirmWatchViewRequest (oldId, ticket, authority, generation, pending)
        && !processor.confirmWatchViewRequest (newId, ticket, authority, generation, pending),
        "neither retired nor fresh lifetime can complete the original ticket");
}

template<class Editor, class View, class Actual, class Id, class HiddenTick, class Refresh, class Show, class Require>
void verifyManualWindowScreen (Editor& editor, View expected, Actual actual, Id id, HiddenTick hiddenTick,
                               Refresh refresh, Show show, Require require)
{
    for (auto path : { VisibilityPath::sameTurn, VisibilityPath::pollHidden })
    {
        show();
        const auto previous = id();
        require (previous != 0 && actual() == expected, "the visible editor has a window and the user-selected TIME width");
        editor->setVisible (false);
        require (id() == 0 && actual() == expected, "local hide retires the window without clearing the chosen TIME width");
        if (path == VisibilityPath::pollHidden) hiddenTick();
        editor->setVisible (true);
        refresh();
        require (id() == 0 && actual() == expected, "local show retains the width and does not revive the hidden window");
        show();
        require (id() != 0 && id() != previous && actual() == expected, "publishing the visible editor opens a fresh window");
    }
}
}

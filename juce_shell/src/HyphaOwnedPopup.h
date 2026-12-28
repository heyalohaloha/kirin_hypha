#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace hypha::owned_popup
{
// Message thread only. Themes can be shared by editors; an open bit or a theme address alone
// cannot identify the front modal. Store exact weak identities of the editor, anchor and windows.
class Registry
{
public:
    using Pointer = juce::Component::SafePointer<juce::Component>;
    using Ticket = std::uint64_t;
private:
    // JUCE visibilityChanged is local to the component being hidden. Watch the existing
    // host ancestor chain too, so hide -> show before the next editor tick is not missed.
    struct EditorWatch final : private juce::ComponentListener
    {
        EditorWatch (Registry& registry, juce::Component& editor) : registry (registry), owner (&editor)
        { refresh(); }
        ~EditorWatch() override { detach(); }
        Registry& registry;
        Pointer owner;
    private:
        std::vector<Pointer> observed;
        void detach()
        {
            for (const auto& component : observed)
                if (auto* live = component.getComponent()) live->removeComponentListener (this);
            observed.clear();
        }
        void refresh()
        {
            detach();
            for (auto* c = owner.getComponent(); c != nullptr; c = c->getParentComponent())
            {
                observed.emplace_back (c);
                c->addComponentListener (this);
            }
        }
        void clear()
        { if (auto* editor = owner.getComponent()) registry.clearWindows (*editor); }
        void componentVisibilityChanged (juce::Component&) override { clear(); }
        void componentParentHierarchyChanged (juce::Component&) override { clear(); refresh(); }
        void componentBeingDeleted (juce::Component& component) override
        {
            clear();
            component.removeComponentListener (this);
            observed.erase (std::remove_if (observed.begin(), observed.end(), [&] (const Pointer& p)
                { return ! p || p.getComponent() == &component; }), observed.end());
        }
    };
public:
    void addEditor (juce::Component& editor)
    {
        if (std::none_of (editors.begin(), editors.end(), [&] (const auto& e) { return e->owner.getComponent() == &editor; }))
            editors.push_back (std::make_unique<EditorWatch> (*this, editor));
    }
    void clearWindows (const juce::Component& editor)
    {
        erase ([&] (const Entry& e) { return e.editor.getComponent() == &editor; });
    }
    void removeEditor (const juce::Component& editor)
    {
        clearWindows (editor);
        editors.erase (std::remove_if (editors.begin(), editors.end(), [&] (const auto& entry)
        { return ! entry->owner || entry->owner.getComponent() == &editor; }), editors.end());
    }
    bool childOf (const juce::Component& editor, const juce::Component& child) const
    { return &editor == &child || editor.isParentOf (&child); }

    template <typename Active>
    Ticket opened (juce::Component& window, juce::Component& anchor, bool root, Active active)
    {
        erase ([] (const Entry& e) { return ! e.editor || ! e.anchor || ! e.window || ! e.root; });
        juce::Component* owner = nullptr;
        for (const auto& editor : editors)
            if (auto* component = editor->owner.getComponent(); component && childOf (*component, anchor))
            {
                if (owner != nullptr) return 0;
                owner = component;
            }
        if (owner == nullptr) return 0;

        auto* rootWindow = root ? &window : nullptr;
        const auto ticket = ++serial;
        auto rootTicket = ticket;
        if (! root)
        {
            // JUCE supplies the original weak top-level target for a submenu, but not its parent
            // window. Two active roots for that very anchor are ambiguous; never guess.
            for (const auto& e : windows)
                if (e.ticket == e.rootTicket && e.anchor.getComponent() == &anchor && active (*e.root.getComponent()))
                {
                    if (rootWindow != nullptr || e.editor.getComponent() != owner) return 0;
                    rootWindow = e.root.getComponent();
                    rootTicket = e.rootTicket;
                }
            if (rootWindow == nullptr) return 0;
        }
        windows.push_back ({ Pointer (owner), Pointer (&anchor), Pointer (&window), Pointer (rootWindow), ticket, rootTicket });
        return ticket;
    }

    void closed (Ticket ticket)
    {
        erase ([&] (const Entry& e) { return e.ticket == ticket || e.rootTicket == ticket; });
    }

    template <typename Active>
    bool owns (const juce::Component& editor, const juce::Component& modal, Active active)
    {
        erase ([] (const Entry& e) { return ! e.editor || ! e.anchor || ! e.window || ! e.root; });
        return std::any_of (windows.begin(), windows.end(), [&] (const Entry& e)
        {
            return e.editor.getComponent() == &editor && e.window.getComponent() == &modal
                && childOf (editor, *e.anchor.getComponent()) && active (modal) && active (*e.root.getComponent());
        });
    }

private:
    struct Entry { Pointer editor, anchor, window, root; Ticket ticket, rootTicket; };
    Ticket serial = 0;
    template <typename Condition> void erase (Condition condition)
    { windows.erase (std::remove_if (windows.begin(), windows.end(), condition), windows.end()); }
    std::vector<std::unique_ptr<EditorWatch>> editors;
    std::vector<Entry> windows;
};

inline Registry& registry()
{
    static Registry value;
    return value;
}
inline bool active (const juce::Component& window)
{ return window.isShowing() && window.isCurrentlyModal (false); }

// These are JUCE's public LookAndFeel hooks surrounding the creation of a root *and* each submenu.
// Options carries the weak top-level target in both (getTargetComponent itself is null for a submenu).
// Neither the L&F pointer, popup peer, current focus, nor a generic Modal flag alone proves ownership.
class MenuCreation
{
public:
    void begin (const juce::PopupMenu::Options& options)
    {
        auto* anchor = options.getTopLevelTargetComponent();
        pending.push_back ({ Registry::Pointer (anchor), anchor && options.getTargetComponent() == anchor });
    }
    void finish (juce::Component& window)
    {
        if (pending.empty()) return;
        const auto c = pending.back();
        pending.pop_back();
        auto* anchor = c.anchor.getComponent();
        if (anchor == nullptr) return;
        const auto ticket = registry().opened (window, *anchor, c.root, active);
        if (ticket == 0) return;

        // preparePopupMenuWindow precedes enterModalState. Attach the close callback on its
        // next message; a popup that vanished before that cannot receive Esc in the meantime.
        const Registry::Pointer safe (&window);
        juce::MessageManager::callAsync ([safe, ticket]
        {
            if (auto* popup = safe.getComponent(); popup != nullptr && active (*popup))
                juce::ModalComponentManager::getInstance()->attachCallback (popup,
                    juce::ModalCallbackFunction::create ([ticket] (int) { registry().closed (ticket); }));
            else
                registry().closed (ticket);
        });
    }
private:
    struct Context { Registry::Pointer anchor; bool root; };
    std::vector<Context> pending;
};
}

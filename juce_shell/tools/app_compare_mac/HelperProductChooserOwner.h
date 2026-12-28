#pragma once

#include "HelperProductSelectionSession.h"
#include "ProductPickerSheet.h"

namespace hypha::app_compare::mac
{
// Serialized on the product helper's AppKit thread. This owns the sheet and
// its control phase only. The capture owner must still establish OS admission
// independently; the chooser does not create a tap or authorize audio.
class HelperProductChooserOwner final
{
    struct State
    {
        State(int fdIn, int parentIn, PostHelperHello offerIn) noexcept
            : fd(fdIn), parent(parentIn), offer(offerIn), selection(fd, parent, offer) {}
        bool peerCurrent(std::uint64_t generation, int coordinator) const noexcept
        {
            return ! finished && generation != 0 && generation == offer.epoch
                && offer.kind == PostHelperHelloKind::offer && allowedPostHelperHello(offer)
                && coordinator == parent && ::getppid() == parent
                && HelperLive::validEndpoint(fd, parent);
        }
        const int fd, parent;
        const PostHelperHello offer;
        HelperProductSelectionSession selection;
        std::optional<PickerChosenSource> decision;
        bool presented = false, finished = false, reported = false;
    };
public:
    using Result = HelperProductSelectionSession::Result;
    HelperProductChooserOwner(int fd, int parent, PostHelperHello offer)
        : state(std::make_shared<State>(fd, parent, offer)) {}
    HelperProductChooserOwner(const HelperProductChooserOwner&) = delete;
    HelperProductChooserOwner& operator=(const HelperProductChooserOwner&) = delete;

    bool present(NSWindow* window, bool explicitChoose)
    {
        auto& s = *state;
        if (s.presented || ! s.peerCurrent(s.offer.epoch, s.parent))
            return false;
        const std::weak_ptr<State> weak = state;
        s.presented = presentProductPickerSheet(window, s.offer.epoch, ::getpid(), s.parent,
            explicitChoose,
            [weak](std::uint64_t epoch, int parent) {
                const auto current = weak.lock();
                return current && current->peerCurrent(epoch, parent);
            },
            [weak](PickerChosenSource chosen) {
                const auto current = weak.lock();
                // The modal callback never reads/writes the private channel.
                if (current && ! current->decision && ! current->finished)
                    current->decision.emplace(std::move(chosen));
            });
        return s.presented;
    }

    bool reportShown() noexcept { return state->presented && state->peerCurrent(state->offer.epoch,state->parent) && state->selection.reportShown(); }

    Result poll() noexcept
    {
        auto& s = *state;
        if (! s.presented || ! s.peerCurrent(s.offer.epoch, s.parent))
            return retire();
        const auto result = s.selection.pollStart();
        if (result == Result::retired || result == Result::closeRequested)
        {
            s.decision.reset();
            s.finished = true;
            return result;
        }
        if (result != Result::idle || ! s.decision)
            return result;
        auto chosen = std::move(*s.decision);
        s.decision.reset();
        if (! chosen.hasSelection())
        {
            s.selection.reportCancellation();
            s.finished = true;
            return Result::retired;
        }
        s.reported = s.selection.reportSelection(std::move(chosen));
        return s.reported ? Result::idle : retire();
    }

    bool selectionReported() const noexcept { return state->reported; }

    PickerChosenSource takeStartGrant() noexcept
    {
        auto& s = *state;
        if (! s.peerCurrent(s.offer.epoch, s.parent))
        {
            retire();
            return {};
        }
        s.finished = true;
        s.decision.reset();
        return s.selection.takeStartGrant();
    }

    Result retire() noexcept
    {
        auto& s = *state;
        s.finished = true;
        s.decision.reset();
        return s.selection.retire();
    }
private:
    const std::shared_ptr<State> state;
};
}

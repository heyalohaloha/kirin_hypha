#pragma once
#include "AutoCurrentItemSpeech.h"
#include "AutoCurrentItemStatus.h"

namespace hypha::measure_face::current_item
{
// Ordinary message-thread transport. The processor supplies one coherent
// current scope and its optional body item; neither may come from file/result
// receipts. serial belongs to the current processor lifetime, not the recipe.
struct ViewPoll
{
    std::uint64_t serial {}, viewGeneration {};
    ExpectedInput expected;
    std::optional<StatusInput> item;
};

class ViewValue
{
public:
    const std::optional<VisibleItem>& visible() const noexcept { return current; }
    std::uint64_t lastAcceptedPoll() const noexcept { return lastPoll; }
    std::optional<VisibleItem> visibleFor (std::uint64_t run) const noexcept
    { return run && run == shownList ? current : std::nullopt; }
    std::optional<VisibleItem> visibleDuringBody (bool ordinaryBody, std::uint64_t run) const noexcept
    { return ordinaryBody ? visibleFor (run) : std::nullopt; }
    bool replace (bool ordinaryAutoActive, std::uint64_t list, std::uint64_t viewGeneration,
                  const std::optional<ViewPoll>& poll) noexcept
    {
        const bool moved = current && (list != shownList || viewGeneration != shownGeneration);
        if (moved) clear();
        if (! ordinaryAutoActive || ! list || ! poll || ! poll->serial
            || poll->viewGeneration != viewGeneration)
            return clear() || moved;
        if (poll->serial <= lastPoll) return moved;
        lastPoll = poll->serial;
        if (list != poll->expected.list) return clear() || moved;
        if (poll->expected.phase == Phase::stopped || poll->expected.phase == Phase::complete)
        {
            if (poll->expected.native.known()) retire (list, poll->expected.native.take);
            return retireCurrent (list) || moved;
        }
        if (! poll->item || (list == retiredList && poll->expected.native.take <= retiredTake)) return clear() || moved;
        auto next = activeLine (*poll->item, poll->expected);
        if (next) { lastList = shownList = list; lastTake = poll->expected.native.take; shownGeneration = viewGeneration; }
        return set (next) || moved;
    }
    bool retireCurrent (std::uint64_t list) noexcept
    {
        if (list && list == lastList) retire (list, lastTake);
        return clear();
    }
    bool clear() noexcept { return set ({}); } // do not reset the consumed view poll ordinal
private:
    void retire (std::uint64_t list, std::uint64_t take) noexcept
    {
        if (list != retiredList) { retiredList = list; retiredTake = take; }
        else if (take > retiredTake) retiredTake = take;
    }
    bool set (std::optional<VisibleItem> next) noexcept
    {
        const auto changed = [&] {
            if (current.has_value() != next.has_value()) return true;
            if (! current) return false;
            if (current->name != next->name || current->item != next->item
                || current->tone.has_value() != next->tone.has_value())
                return true;
            return current->tone && (current->tone->programHz != next->tone->programHz
                || current->tone->stimulusCentiDbfs != next->tone->stimulusCentiDbfs);
        }();
        current = next;
        return changed; // a newer accepted tick with identical text need not repaint
    }
    std::uint64_t lastPoll {}, lastList {}, lastTake {}, retiredList {}, retiredTake {};
    std::uint64_t shownList {}, shownGeneration {};
    std::optional<VisibleItem> current;
};
}

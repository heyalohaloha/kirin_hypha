#pragma once

#include "HyphaFaultCodes.h"
#include "HyphaLanguage.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace hypha::fault
{
// All state belongs to one editor. Polls cannot restart a dismissed notice.
// A later explicit failure is a new event, even when its remedy is identical.
class Notices
{
public:
    enum class Source { producer, measure, reference, app, metric, restore, count };

    constexpr void observe (Source source, Id id)
    {
        auto& item = slots[static_cast<size_t> (source)];
        if (item.id != id) item = { id, false };
    }

    constexpr void observeMeasurement (Id id, double now, bool ready)
    {
        // The registry forgets a rejected PRE before the notice has had 30 seconds.
        // Only a new report starts the timer. A confirmed ready pair clears it early.
        if (id == Id::build && slots[static_cast<size_t> (Source::measure)].id != id)
            report (id, now);
        else if (ready && id != Id::build)
            resolved (Id::build);
        observe (Source::measure, id);
    }

    constexpr void report (Trigger issue, double now)
    {
        if (const auto* entry = find (issue.id))
        {
            advance (now);
            auto& action = actions[entry - table];
            action = { issue.id, 30., ++sequence, action.pending | issue.bit(), issue.bit() };
            // Start counting only when current() actually presents the new notice.
            showing = Id::none;
        }
    }

    constexpr void resolved (Trigger issue)
    {
        if (const auto* entry = find (issue.id))
        {
            auto& action = actions[entry - table];
            action.pending &= ~issue.bit();
            action.last &= ~issue.bit();
            if (action.pending == 0) action = {};
        }
    }

    void resolvedSave()
    {
        for (const auto& issue : { Trigger (Id::write), Trigger (Id::write, Operation::result), Trigger (Id::receipt), Trigger (Id::prepare) })
            resolved (issue);
    }

    // The failure the notice is about now, not an earlier one that shares its code.
    constexpr bool latest (Trigger issue) const
    {
        const auto* entry = find (issue.id);
        return entry != nullptr && actions[entry - table].last == issue.bit();
    }

    // The APP or Reference page shows this itself: its own state, not the answer to a press just made.
    constexpr bool toldByPage (Id id) const
    {
        const auto* entry = find (id);
        return entry != nullptr && (id != Id::link || actions[entry - table].order == 0)
            && (slots[static_cast<size_t> (Source::app)].id == id || slots[static_cast<size_t> (Source::reference)].id == id);
    }

    constexpr void dismiss (Id id)
    {
        if (const auto* entry = find (id)) actions[entry - table] = {};
        for (auto& slot : slots)
            if (slot.id == id) slot.closed = true;
    }

    constexpr Id current (double now, bool visible = true)
    {
        advance (now);
        showing = Id::none;
        if (! visible) return showing;
        std::uint64_t latest = 0;
        for (const auto& action : actions)
            if (action.order > latest)
            {
                latest = action.order;
                showing = action.id;
            }
        if (showing != Id::none) return showing;
        for (const auto& slot : slots)
            if (! slot.closed && slot.id != Id::none) return slot.id;
        return Id::none;
    }
private:
    // Only a visible action consumes its 30 seconds. Polls do not extend it.
    constexpr void advance (double now)
    {
        if (const auto* entry = find (showing))
        {
            auto& action = actions[entry - table];
            if (now > last) action.remaining -= now - last;
            if (action.remaining <= 0.) action = {};
        }
        last = now;
    }
    struct Slot { Id id = Id::none; bool closed = false; };
    struct Action { Id id = Id::none; double remaining = 0.; std::uint64_t order = 0; unsigned pending = 0, last = 0; };
    std::array<Slot, static_cast<size_t> (Source::count)> slots {};
    std::array<Action, std::size (table)> actions {};
    Id showing = Id::none;
    std::uint64_t sequence = 0;
    double last = 0.;
};

struct Copy
{
    juce::String first, next, code;
    juce::String full() const { return first + "\n" + next + "\n" + code; }
};

inline Copy copy (Id id)
{
    if (const auto* item = find (id))
    {
        const auto space = i18n::current() == i18n::Language::japanese ? "" : " ";
        return { i18n::tr (item->event) + space + i18n::tr (item->impact), i18n::tr (item->action),
                 i18n::tr ("Code %1").replace ("%1", item->code) };
    }
    return {};
}

// The code has its own last line so the action never competes with it.
struct Layout
{
    Copy words;
    juce::Font body, legend;
    int first, next, code;

    static int heightFor (const juce::String& text, const juce::Font& font, int width)
    {
        return 1 + static_cast<int> (std::ceil (text_style::shownWrappedHeight (text, font, width)));
    }
    Layout (Id id, const presentation::Context& context, int width, const juce::String& detail = {})
        : words (detail.isEmpty() ? copy (id) : Copy { i18n::tr (detail), copy (id).next, copy (id).code }),
          body (labelFont (context, typography::TextRole::noticeCompact)),
          legend (labelFont (body, juce::jmax (11.f, body.getHeight() - 2.f))),
          first (heightFor (words.first, body, width)),
          next (heightFor (words.next, body, width)),
          code (heightFor (words.code, legend, width)) {}
    int height() const { return first + next + code; }

    void draw (juce::Graphics& g, juce::Rectangle<int> room, int buttonEdge = 0) const
    {
        g.setColour (COL_NORMAL);
        g.setFont (labelFont (body, body.getHeight()));
        text_style::drawLines (g, words.first, room.removeFromTop (first), juce::Justification::centredLeft, 6);
        text_style::drawLines (g, words.next, room.removeFromTop (next), juce::Justification::centredLeft, 6);
        g.setFont (labelFont (legend, legend.getHeight()));
        room.setLeft (juce::jmax (room.getX(), buttonEdge));
        text_style::drawText (g, words.code, room.removeFromTop (code), juce::Justification::centredRight);
    }
};
}

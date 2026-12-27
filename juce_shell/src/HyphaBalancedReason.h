#pragma once

#include "HyphaBalancedReasonPlan.h"
#include "HyphaStopReasonWrap.h"
#include "HyphaTextStyle.h"

namespace hypha::measure_face
{
// Each paragraph keeps the old narrowest width, row height and paragraph gap.
// A repeated frame reuses geometry, not painted pixels or audio state.
inline void drawBalancedReason (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> room)
{
    using text_style::LabelPolicy;
    const auto font = g.getCurrentFont();
    const auto shown = text_style::shownText (text);
    const auto paragraphs = juce::StringArray::fromLines (shown);
    const auto heightAt = [&] (const juce::String& value, int width) {
        return text_style::shownWrappedHeight (value, font, juce::jmax (1, width), LabelPolicy::fixed); };
    using Plans = text_style::PaintMemo<std::tuple<juce::String, juce::Font, int>, ReasonPlacement, 8>;
    const auto plans = kept_art::memo<Plans> (kept_art::Item::balancedReasons);
    const auto plan = plans->get ({ shown, font, room.getWidth() }, shown.length() <= 512,
                                 [&] { return measureReasonPlacement (paragraphs, room.getWidth(), heightAt); });
    auto y = float (room.getY());
    std::size_t i = 0;
    for (const auto& paragraph : paragraphs)
    {
        const auto& placement = plan.paragraphs[i++];
        const auto top = juce::roundToInt (y);
        const auto bounds = room.withY (top).withHeight (juce::jmax (0, room.getBottom() - top));
        const auto oldRoom = bounds.withWidth (placement.width);
        if (! text_style::stop_reason::drawIfBalanced (
                g, paragraph, oldRoom, bounds.getWidth(), juce::Justification::topLeft))
            text_style::drawLines (g, paragraph, oldRoom, juce::Justification::topLeft, 12, LabelPolicy::fixed);
        y += placement.fullHeight + plan.gap;
    }
}
} // namespace hypha::measure_face

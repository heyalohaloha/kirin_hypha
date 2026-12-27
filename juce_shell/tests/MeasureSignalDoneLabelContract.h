#pragma once
#include "MeasureStopReasonWrapContract.h"
#include "../src/HyphaMeasurePainter.h"

// Real fonts and both languages: linked with the UI render contract, not the
// geometry-only surface contract.
namespace hypha::measure_face::compact_action_test
{
inline bool signalDoneKeepsRealLabels() noexcept
{
    constexpr int dimensions[][2] { {300,200}, {600,400}, {900,600}, {904,727} };
    for (const auto& size : dimensions)
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage scoped (language);
            const auto context = presentation::forEditor (size[0], size[1]);
            const Box body { 0, 0, size[0] - 16, size[1] - 80 };
            const MeasureLayout layout (MeasureLayout::content (body));
            const auto strip = body.reduced (8).removeFromTop (26);
            const auto modes = modeControlWidth (strip.getWidth());
            const auto signal = signalActionWidth (strip.getWidth());
            const auto face = labelFont (context, typography::TextRole::action);
            for (const bool pins : { false, true })
                for (const bool plan : { false, true })
                {
                    const auto slots = signalDoneControls (body, layout, context, pins, plan);
                    const auto room = slots.saveWidth + slots.headerWidth;
                    if (text_style::shownWidth (face, "Save result") > room - 8) return false;
                    if (slots.headerWidth != 0)
                    {
                        if (slots.planWidth || signalPlanHeading (layout, slots.headerWidth).getRight()
                            > layout.header.getRight() - slots.headerWidth) return false;
                    }
                    else
                    {
                        if (slots.saveX < signal || slots.saveX + slots.saveWidth
                            > strip.getWidth() - modes - (pins ? 122 : 0)) return false;
                        if (slots.planWidth && slots.planX < slots.saveX + slots.saveWidth) return false;
                    }
                }
            const auto confirm = i18n::tr (juce::String::fromUTF8 (u8"Check −60 dBFS"));
            const int w = layout.controls.getWidth();
            const auto bottom = signalBottomSizes (w, signalButtonWidth (context, confirm, 132),
                signalButtonWidth (context, "LOCK", 58), signalButtonWidth (context, "RESULT", 64));
            if (text_style::shownWidth (face, confirm) > bottom.repeat - 10
                || (! bottom.split && bottom.repeat + bottom.lock + bottom.toggle > w)) return false;
            if (layout.showsFamilyStrip())
            {
                const auto family = MeasureLayout::displayFamily ("LEVEL x FREQ");
                const auto familyFace = labelFont (face, 14.f);
                const auto row = layout.familyRow (3).reduced (4, 0);
                if (text_style::shownWidth (familyFace, family) > row.getWidth()
                    && text_style::shownWrappedHeight (family, familyFace, row.getWidth()) > row.getHeight())
                    return false;
            }
        }
    return true;
}
}

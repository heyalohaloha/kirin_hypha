#pragma once

#include "SpaceLiveContract.h"
#include "../src/HyphaSpacePainter.h"

namespace hypha::tests
{
/// 音量が違っても形は枠の半分〜8 割を使い、L だけ・R だけの向きは変わらず、小さな揺れでは段が動かない。
inline void verifySpaceAutoScale()
{
    space_live::LiveTap tap; tap.prepare (48'000);
    juce::Component owner; owner.setVisible (true);
    space_live::Display screen (owner, [] {}); screen.setSource (&tap); screen.setPresented (true);
    std::int64_t position = 0;
    const auto feed = [&] (float left, float right) {
        std::array<float, 3840 * 2> data {};
        for (int i = 0; i < 3840; ++i)
        {
            const float wave = std::sin ((float) i * 0.13f);
            data[(std::size_t) i * 2] = left * wave; data[(std::size_t) i * 2 + 1] = right * wave;
        }
        tap.push (data.data(), 3840, 2, true, true, position, 0); position += 3840;
        screen.refresh (0);
    };
    for (const float level : { 0.9f, 0.25f, 0.05f })
        for (const auto& [left, right] : { std::pair { 1.0f, 0.0f }, std::pair { 0.0f, 1.0f },
                                          std::pair { 1.0f, -1.0f }, std::pair { 1.0f, 1.0f } })
        {
            tap.interrupt(); screen.refresh (0); position = 0;
            feed (level * left, level * right);
            const float used = level * screen.zoom();
            space_live_contract::require (used > 0.48f && (used <= 0.78f || screen.zoom() == 1.0f),
                                        "the shape uses roughly 6-7 tenths; a loud one is never shrunk");
        }
    tap.interrupt(); screen.refresh (0); position = 0;
    feed (0.25f, 0.25f);
    const float first = screen.zoom();
    feed (0.23f, 0.23f); feed (0.26f, 0.26f);
    space_live_contract::require (screen.zoom() == first, "small level changes keep the step");
    feed (0.6f, 0.6f);
    const float lower = screen.zoom();
    space_live_contract::require (lower < first && 0.6f * lower <= 0.78f, "a louder passage steps down at once");
    for (int i = 0; i < space_mist::Scale::raiseAfter; ++i) feed (0.1f, 0.1f);
    space_live_contract::require (screen.zoom() == lower, "a short quiet passage keeps the step");
    float before = lower;
    for (int i = 0; i < space_mist::Scale::raiseOver; ++i)
    {
        feed (0.1f, 0.1f);
        space_live_contract::require (screen.zoom() > before && screen.zoom() < before * 1.25f,
                                      "a quiet passage of 1.5 seconds steps up continuously, without a jump");
        before = screen.zoom();
    }
    const float held = screen.zoom();
    space_live_contract::require (held == space_mist::Scale::fitting (0.1f), "the raise ends on the step after 300 ms");
    feed (0.0f, 0.0f);
    space_live_contract::require (screen.zoom() == held, "silence does not move the step");
    tap.interrupt(); screen.refresh (0); position = 0;
    feed (0.6f, 0.6f);
    for (int i = 0; i < space_mist::Scale::raiseAfter + space_mist::Scale::raiseOver + 1; ++i)
        feed (i == 40 ? 0.2f : 0.1f, i == 40 ? 0.2f : 0.1f);
    space_live_contract::require (screen.zoom() == space_mist::Scale::fitting (0.2f),
                                  "the raise fits the loudest moment of the quiet passage");
}
/// L だけの音は左上、R だけの音は右上へ伸びる（80 ms の線も、3 秒の密度も）。
inline void verifySpaceDirection (const KirinMeterSession& stereo)
{
    const juce::Rectangle<int> panel { 0, 0, 900, 550 };
    const auto context = presentation::forEditor (900, 600);
    const auto plot = space_field::plotBounds (panel, false, context);
    for (const bool left : { true, false })
    {
        space_live::LiveTap tap; tap.prepare (48'000);
        juce::Component owner; owner.setVisible (true);
        space_live::Display screen (owner, [] {}); screen.setSource (&tap); screen.setPresented (true);
        const float one[2] { left ? 0.5f : 0.0f, left ? 0.0f : 0.5f };
        tap.push (one, 1, 2, true, false, 0, 0); screen.refresh (0);
        juce::Image live (juce::Image::ARGB, 400, 400, true);
        { juce::Graphics g (live); screen.paint (g, live.getBounds().toFloat()); }
        int near = 0, far = 0;
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 400; ++x)
                if (live.getPixelAt (x, y).getAlpha() > 0) ++((x < 200) == left ? near : far);
        space_live_contract::require (near > 0 && far == 0, "left runs upper left and right runs upper right");

        // 公開の 3 秒 field は L が右半分。描く時に同じ向きへ返す。
        auto meter = stereo;
        for (auto& bin : meter.field_density) bin = 0u;
        const auto blank = meter;
        constexpr int bins = (int) KIRIN_STEREO_FIELD_SIZE;
        meter.field_density[(bins / 4) * bins + (left ? 3 * bins / 4 : bins / 4)] = 255u;
        const auto paint = [&] (const KirinMeterSession& m)
        {
            juce::Image image (juce::Image::ARGB, 900, 550, true);
            juce::Graphics g (image);
            space_field::paint (g, panel, m, {}, true, true, false, context);
            return image;
        };
        const auto with = paint (meter), without = paint (blank);
        near = far = 0;
        for (int y = plot.getY(); y < plot.getBottom(); ++y)
            for (int x = plot.getX(); x < plot.getRight(); ++x)
                if (with.getPixelAt (x, y) != without.getPixelAt (x, y))
                    ++((x < plot.getCentreX()) == left ? near : far);
        space_live_contract::require (near > 0 && far == 0, "left runs upper left and right runs upper right");
    }
}
}

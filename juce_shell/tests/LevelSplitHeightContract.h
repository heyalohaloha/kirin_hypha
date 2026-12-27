#pragma once

#include "../src/HyphaCaptureHistoryGeometry.h"
#include "../src/HyphaObservatoryView.h"
#include "CompactReviewShowcase.h"
#include <iostream>
#include <memory>

namespace hypha::tests
{
// 図の線の区画は、図の出るどの大きさ・形・対象でも 40px 以上（読める高さ）。表は実際の画面から読む。
template <typename Require>
void verifyLevelGraphHeights (Require require)
{
    using namespace observatory;
    constexpr int readable = 40;
    struct Face { const char* name; Role role; bool delta, track, guide; };
    const std::array<Face, 5> faces {{
        { "POST 2MIX", Role::post, false, false, false },
        { "DELTA", Role::post, true, false, false },
        { "POST TRACK", Role::post, false, true, false },
        { "PRE", Role::pre, false, false, false },
        { "POST GUIDE", Role::post, false, false, true },
    }};
    int smallest = 1000, checked = 0;
    for (const auto& face : faces)
        for (const int width : { 525, 540, 561, 600, 660, 699, 747, 750, 825, 897, 900 })
        {
            const int height = (width * 2 + 1) / 3;
            const auto view = std::make_unique<View> (face.role);
            view->setSize (width, height);
            view->setDisplayedEditorSize (width, height);
            view->setDomain (Domain::level);
            if (face.delta) view->setTarget (ObservationTarget::delta);
            if (face.track) view->setMeterContext (meter_context::MeterContext::trackStem);
            if (face.guide) view->setGuide ("CONNECT  WORK", {}, true);
            view->setObservatoryFrame (compact_review::frame(), true);
            view->setHistory (compact_review::history());
            std::cout << "GRAPH " << face.name << " " << width << "x" << height;
            for (const int position : { 0, 167, 333, 500, 667, 833, 1000 })
            {
                view->levelSplit.setPosition (position);
                view->createComponentSnapshot (view->getLocalBounds(), true, 1.0f);
                const auto layout = capture_history::layoutFor (view->levelHistoryBoundsForTest(), view->levelSplit.headerExtra());
                const auto plot = juce::roundToInt (layout.sharedPlot.getHeight());
                // PRE と POST の帯が出る時は、その上の線の高さで見る。初めの形の帯は 600 幅から上で必ず出る。
                const auto band = capture_history::chainBandHeight (layout);
                require (band == 0.0f || plot - juce::roundToInt (band) >= readable,
                         "the comparison band leaves the loudness line readable", __LINE__);
                require (width < 600 || position != level_split::defaultPosition || face.track || face.guide || band > 0.0f,
                         "the default layout keeps the comparison band", __LINE__);
                std::cout << " " << position << "=" << plot << "/" << view->levelSplit.numbers();
                smallest = juce::jmin (smallest, plot);
                ++checked;
            }
            std::cout << std::endl;
        }
    std::cout << "GRAPH smallest " << smallest << " of " << checked << std::endl;
    require (smallest >= readable, "the LEVEL graph keeps a readable height at every size and layout", __LINE__);
}
}

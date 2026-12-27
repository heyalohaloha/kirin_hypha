#pragma once
#include "../src/HyphaObservatoryView.h"
#include <iostream>
#include <memory>

// SIGNAL の下の知らせが 1 行・2 行・1 行と替わっても、下の釦の列は知らせに重ならず、確認の釦は動かない。
namespace hypha::tests
{
inline bool verifySignalFooterLayout()
{
    const std::unique_ptr<observatory::View> heap (new observatory::View (observatory::Role::post));
    auto& view = *heap;
    view.setVisible (true);
    view.setSize (900, 619);
    view.setDomain (observatory::Domain::measure);
    view.restoreMeasureMode (2u);
    measure_face::AutoSnapshot run;
    run.run = 81;
    view.setAutoSnapshot (run);
    measure_face::SignalSnapshot plan;
    plan.selection.origin = { 81, 1 }; plan.selection.plan = 91; plan.selection.sampleRate = 48000;
    plan.selection.buffer = 256; plan.selection.repeats = 1; plan.selection.host = "UI fixture"; plan.selection.format = "AU";
    plan.selection.family = "RESPONSE";
    plan.selection.segments.push_back ({ measure_face::Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
    plan.plans.push_back (plan.selection);
    view.setSignalSnapshot (plan);
    view.setSignalControls (1, true);
    bool valid = true;
    juce::Point<int> held;
    for (const auto* notice : { "", "Sine", "Sine\nSweep", "Sine", "" })
    {
        view.setFeedback (notice);
        const auto strip = view.statusStripBounds();
        auto* repeat = view.findChildWithID ("measure-repeat");
        if (repeat == nullptr || ! repeat->isVisible()) { std::cerr << "SIGNAL footer: no confirm button\n"; return false; }
        for (const auto* id : { "measure-wave", "measure-hz", "measure-dbfs", "measure-lock", "measure-repeat" })
            if (auto* button = view.findChildWithID (id); button != nullptr && button->isVisible()
                && (button->getBounds().intersects (strip) || ! view.bodyBounds().contains (button->getBounds())))
            {
                std::cerr << "SIGNAL footer overlap: " << id << " " << button->getBounds().toString()
                          << " strip " << strip.toString() << " body " << view.bodyBounds().toString() << '\n';
                valid = false;
            }
        std::cout << "SIGNAL footer [" << juce::String (notice).replace ("\n", "/") << "] strip " << strip.toString()
                  << " confirm " << repeat->getBounds().toString() << '\n';
        if (held.isOrigin()) held = repeat->getBounds().getCentre();
        else if (held != repeat->getBounds().getCentre())
        {
            std::cerr << "SIGNAL footer moved the confirm button: " << held.toString() << " -> "
                      << repeat->getBounds().getCentre().toString() << '\n';
            valid = false;
        }
    }
    return valid;
}
}

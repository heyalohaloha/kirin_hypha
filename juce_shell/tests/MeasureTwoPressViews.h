#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "MeasureAutoFaceSizesContract.h"
#include <memory>

// The screens of one measurement, set only through the view's public calls, so the same
// states can be drawn from an older source for a before picture.
namespace hypha::tests::two_press
{
using namespace measure_face;
struct Screen
{
    const char* name;
    const char* status;
    SessionStage stage;
    bool signal = false, filled = false;
};
inline std::unique_ptr<observatory::View> show (const Screen& screen, int width, int height)
{
    auto view = std::make_unique<observatory::View> (observatory::Role::post);
    view->addToDesktop (juce::ComponentPeer::windowIsTemporary); // Start is offered only to a window on screen
    view->setVisible (true);
    view->setSize (width, height);
    view->setDomain (observatory::Domain::measure);
    view->restoreMeasureMode (screen.signal ? 2 : 0);
    view->setMeasurePath (true, false, true);
    view->onSignalRequest = [] (bool, auto, auto) {};
    view->onMeasureRequest = [] (const auto&) { return false; };
    view->onMeasureSaveFile = [] (auto) {};
    view->onActionNotice = [] (const juce::String&) {};
    view->restoreAutoPlanMinutes (6, 30);
    view->restoreAutoPlan (0);
    view->syncProductPanel (true);
    view->readProductSnapshots = [] (auto&, auto&) { return false; }; // as the product: a reader is bound
    view->setSignalControls (71, true);
    const auto status = juce::String::fromUTF8 (screen.status);
    AutoSnapshot shot;
    if (screen.filled) shot = auto_face_sizes::filled (screen.stage);
    shot.run = 81; shot.revision = 3; shot.stage = screen.stage; shot.status = status;
    if (screen.stage == SessionStage::complete) { shot.measured = 34; shot.decided = 34; shot.fileToken = 71; }
    if (screen.signal)
    {
        AutoSnapshot held; held.run = 81;
        held.stage = screen.stage == SessionStage::measuring ? screen.stage : SessionStage::idle;
        view->setAutoSnapshot (held);
        SignalSnapshot plan;
        plan.status = status;
        plan.selection.origin = { 81, 1 }; plan.selection.plan = 91; plan.selection.sampleRate = 48000;
        plan.selection.buffer = 256; plan.selection.repeats = 1; plan.selection.host = "UI fixture";
        plan.selection.format = "VST3"; plan.selection.family = "RESPONSE";
        plan.selection.segments.push_back ({ Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
        plan.plans.push_back (plan.selection);
        view->setSignalSnapshot (plan);
    }
    else
    {
        view->setAutoSnapshot (shot);
        if (shot.fileToken != 0) view->setMeasureFilePresentation (shot.fileToken);
    }
    view->setSignalControls (71, true);
    if (status.startsWith ("PRESS "))
        for (int i = 0; i < 13; ++i) { juce::Thread::sleep (100); view->setSignalControls (71, true); }
    return view;
}
inline void picture (observatory::View& view, const juce::String& folder, const juce::String& name)
{
    const juce::File file = juce::File (folder).getChildFile (name + ".png");
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    if (auto stream = file.createOutputStream())
        juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), *stream);
}
}

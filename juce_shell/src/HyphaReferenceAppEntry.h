#pragma once

#include "HyphaLanguage.h"
#include "HyphaTextButton.h"
#include "HyphaTheme.h"
#include "app_compare/PostHelperRefControl.h"

namespace hypha::reference_ui
{
class AppEntry final : public juce::Component
{
public:
    using Phase = app_compare::PostAppSnapshot::Phase;
    using Reason = app_compare::PostHelperLifecycle::Reason;

    AppEntry()
    {
        setComponentID ("reference-app-entry");
        choose.setComponentID ("reference-app-choose");
        start.setComponentID ("reference-app-start");
        stop.setComponentID ("reference-app-stop");
        status.setComponentID ("reference-app-status");
        status.setColour (juce::Label::textColourId, COL_TEXT_SECONDARY);
        status.setJustificationType (juce::Justification::centredLeft);
        status.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (choose);
        addAndMakeVisible (start);
        addAndMakeVisible (stop);
        addAndMakeVisible (status);
    }

    HyphaTextButton choose { "Choose app" };
    HyphaTextButton start { "Start" };
    HyphaTextButton stop { "Stop" };

    // The text is English here; the buttons and the status line show it through the Japanese catalog.
    void display (app_compare::PostAppSnapshot snapshot)
    {
        const auto phase = snapshot.phase;
        const bool idle = phase == Phase::idle || phase == Phase::unavailable;
        const bool ready = snapshot.generation != 0 && phase == Phase::ready;
        const bool active = snapshot.generation != 0 && (phase == Phase::matching || phase == Phase::listening);
        const bool pending = phase == Phase::opening || phase == Phase::choosing;
        choose.setEnabled (idle || ready);
        start.setEnabled (ready);
        stop.setEnabled (pending || ready || active);
        const auto message = [&]
        {
            if (pending) return hypha::i18n::tr ("Select an app.");
            if (ready) return hypha::i18n::tr ("Ready to compare.");
            if (active && phase == Phase::matching) return hypha::i18n::tr ("Preparing comparison.");
            if (active && phase == Phase::listening) return hypha::i18n::tr ("Playing comparison audio.");
            if (phase == Phase::recovering)
                return snapshot.aOutputConfirmed ? hypha::i18n::tr ("Returned to A.")
                                                 : hypha::i18n::tr ("Ending comparison.");
            switch (snapshot.reason)
            {
                case Reason::permission: return hypha::i18n::tr ("Audio capture is not allowed.");
                case Reason::protectedAudio: return hypha::i18n::tr ("Protected audio cannot be compared.");
                case Reason::closed: return hypha::i18n::tr ("The selected app closed.");
                case Reason::helperExited: return hypha::i18n::tr ("The helper app quit.");
                case Reason::deadline: return hypha::i18n::tr ("Comparison timed out.");
                case Reason::startFailure: return hypha::i18n::tr ("Comparison could not start.");
                case Reason::captureUnavailable: return hypha::i18n::tr ("Cannot get audio from the app.");
                case Reason::owner: return hypha::i18n::tr ("Comparison was interrupted.");
                case Reason::none:
                case Reason::returned:
                case Reason::stopped: break;
            }
            return hypha::i18n::tr ("Choose an app to compare.");
        };
        status.setText (message(), juce::dontSendNotification);
    }

    void resized() override
    {
        auto row = getLocalBounds().reduced (4, 2);
        choose.setBounds (row.removeFromLeft (98));
        row.removeFromLeft (4);
        start.setBounds (row.removeFromLeft (50));
        row.removeFromLeft (4);
        stop.setBounds (row.removeFromLeft (50));
        row.removeFromLeft (10);
        status.setBounds (row);
    }

private:
    juce::Label status;
};
}

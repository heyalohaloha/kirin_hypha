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
            if (ready) return readyMessage (snapshot.selectedName);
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
                case Reason::level: return hypha::i18n::tr ("Cannot safely match the levels.");
                case Reason::noSignal: return hypha::i18n::tr ("Play audio in both apps.");
                case Reason::owner: return hypha::i18n::tr ("Comparison was interrupted.");
                case Reason::none:
                case Reason::returned:
                case Reason::stopped: break;
            }
            return hypha::i18n::tr ("Choose an app to compare.");
        };
        const auto line = message();
        status.setFont (displayTextFont (line, presentation::defaultContext(), typography::TextRole::body,
                                         typography::Composition::information,
                                         status.getLocalBounds().reduced (6, 2).toFloat()));
        status.setText (line, juce::dontSendNotification);
        status.setTooltip (line);
    }

    void resized() override
    {
        auto row = getLocalBounds().reduced (4, 2);
        const bool narrow = getWidth() < 500;
        choose.setBounds (row.removeFromLeft (narrow ? 82 : 98));
        row.removeFromLeft (4);
        start.setBounds (row.removeFromLeft (narrow ? 42 : 50));
        row.removeFromLeft (4);
        stop.setBounds (row.removeFromLeft (narrow ? 42 : 50));
        row.removeFromLeft (10);
        status.setBounds (row);
    }

private:
    juce::String readyMessage (const app_compare::PostAppSnapshot::DisplayName& label) const
    {
        const auto name = displayableText (juce::String::fromUTF8 (label.data(), static_cast<int> (label.size())).trim());
        const auto fits = [this] (const juce::String& text)
        {
            const auto font = displayTextFont (text, presentation::defaultContext(), typography::TextRole::body,
                                               typography::Composition::information);
            return font.getStringWidthFloat (text) <= static_cast<float> (status.getWidth()) - 12.0f;
        };
        if (name.isNotEmpty())
        {
            const auto full = hypha::i18n::tr ("Compare with %1. Press Start.").replace ("%1", name);
            if (fits (full)) return full;
            const auto compact = hypha::i18n::tr ("%1 - Press Start.");
            const auto shortLine = compact.replace ("%1", name);
            if (fits (shortLine)) return shortLine;
            // Shorten only the name, preserving the next action.
            for (int n = juce::jmin (name.length() - 1, 48); n > 0; --n)
            {
                const auto line = compact.replace ("%1", name.substring (0, n) + "...");
                if (fits (line)) return line;
            }
        }
        return hypha::i18n::tr ("Press Start to compare.");
    }

    juce::Label status;
};
}

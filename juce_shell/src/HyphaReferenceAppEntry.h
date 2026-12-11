#pragma once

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

    HyphaTextButton choose { "", true, text_style::LabelPolicy::fixed };
    HyphaTextButton start { "", true, text_style::LabelPolicy::fixed };
    HyphaTextButton stop { "", true, text_style::LabelPolicy::fixed };

    void display (app_compare::PostAppSnapshot snapshot, bool japanese)
    {
        const auto text = [japanese] (const char* ja, const char* en)
        {
            return juce::String::fromUTF8 (japanese ? ja : en);
        };
        const auto phase = snapshot.phase;
        const bool idle = phase == Phase::idle || phase == Phase::unavailable;
        const bool ready = snapshot.generation != 0 && phase == Phase::ready;
        const bool active = snapshot.generation != 0 && (phase == Phase::matching || phase == Phase::listening);
        const bool pending = phase == Phase::opening || phase == Phase::choosing;
        choose.setButtonText (text (u8"APPを選ぶ", "Choose app"));
        start.setButtonText (text (u8"開始", "Start"));
        stop.setButtonText (text (u8"停止", "Stop"));
        choose.setEnabled (idle || ready);
        start.setEnabled (ready);
        stop.setEnabled (pending || ready || active);
        const auto message = [&]
        {
            if (pending) return text (u8"アプリを選択してください。", "Select an app.");
            if (ready) return text (u8"比較できます。", "Ready to compare.");
            if (active && phase == Phase::matching) return text (u8"比較を準備しています。", "Preparing comparison.");
            if (active && phase == Phase::listening) return text (u8"比較音を再生しています。", "Playing comparison audio.");
            if (phase == Phase::recovering)
                return snapshot.aOutputConfirmed ? text (u8"Aに戻りました。", "Returned to A.")
                                                 : text (u8"比較を終了しています。", "Ending comparison.");
            if (snapshot.reason == Reason::permission)
                return text (u8"収録が許可されていません。", "Capture permission was denied.");
            if (phase != Phase::idle) return text (u8"比較できません。", "Cannot compare.");
            return text (u8"比較するアプリを選択。", "Choose an app to compare.");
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

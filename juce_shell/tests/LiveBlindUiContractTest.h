#pragma once
#include "../src/HyphaLiveBlindComponent.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaSurfaceMaterial.h"
#include "../src/HyphaLiveCompareRecoveryText.h"
#include "EditorReachabilityCheck.h"
#include "ShownLabelHeight.h"
#include <cmath>
#include <iostream>

namespace hypha::tests
{
inline void verifyLiveBlindUiContract()
{
    const auto require = [] (bool value, const char* what)
    {
        if (! value) { std::cerr << "Live Blind UI: " << what << '\n'; std::exit (1); }
    };
    using Stage = live_compare::BlindStage;
    live_blind_ui::Component view;
    const auto button = [&] (const char* id)
    { return dynamic_cast<juce::Button*> (view.findChildWithID (id)); };
    const auto requireFixedLabel = [&] (HyphaTextButton& action, const juce::String& literal,
                                        presentation::Context context, bool checkPixels)
    {
        require (action.getButtonText() == literal && action.displayedText() == literal,
                 "REVEAL and END keep their literal labels in both languages");
        const auto font = monoFont (context, typography::TextRole::action);
        const auto area = action.getLocalBounds().reduced (6, 2);
        require (font.getStringWidthFloat (literal) <= area.getWidth()
            && area.getHeight() >= std::ceil (typography::resolve (
                context, typography::TextRole::action).lineHeight), "fixed label fits whole at its painted font");
        if (!checkPixels || !action.isVisible()) return;
        const auto render = [&] (bool text) {
            juce::Image image (juce::Image::ARGB, action.getWidth(), action.getHeight(), true);
            juce::Graphics g (image); g.fillAll (BG);
            if (text) action.paintEntireComponent (g, true);
            else
            {
                const key_light::Scope light (action);
                surface_material::paintControl (g, action.getLocalBounds().toFloat().reduced (0.5f),
                    false, false, action.getToggleState(), COL_FLORA_BR);
            }
            return image;
        };
        const auto actual = render (true), plate = render (false);
        juce::Image mask (juce::Image::ARGB, action.getWidth(), action.getHeight(), true);
        juce::Graphics g (mask); g.setColour (juce::Colours::white);
        g.setFont (monoFont (context, typography::TextRole::action));
        // Literal English is the independent pixel oracle; it never uses the translation policy.
        g.drawText (literal, area, juce::Justification::centred, false);
        int glyphs = 0, visible = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (mask.getPixelAt (x, y).getAlpha() >= 160)
                {
                    const auto brightness = [] (juce::Colour c) {
                        return int (c.getRed()) + int (c.getGreen()) + int (c.getBlue()); };
                    ++glyphs;
                    visible += brightness (actual.getPixelAt (x, y))
                        - brightness (plate.getPixelAt (x, y)) > 30;
                }
        require (glyphs > 5 && visible * 5 >= glyphs * 4,
                 "actual enabled and disabled controls paint the full English REVEAL or END glyphs");
    };
    const auto preview = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
    int cases = 0;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        {
            live_compare::LiveBlindStatus result;
            result.stage = Stage::active; result.candidate = true; result.trial.revealed = true;
            result.prolongedWait = true; result.candidateHostInactive = true;
            result.observation = live_compare::RecoveryReason::notWritten; // lagging PRE2 status behind host stop
            view.setState (result, false, 1.0f);
            const auto halted = view.screen();
            require (halted.guidanceShown && halted.cause == "DAW playback stopped"
                && halted.recovery == "DAW stopped. Play; check output."
                && text_style::shownText (halted.cause) == (language == i18n::Language::japanese
                    ? juce::String::fromUTF8 (u8"DAWの再生が停止しました") : juce::String ("DAW playback stopped")),
                "stopped A/B RESULT prioritizes transport in English and Japanese");
            view.setState (result, true, 1.0f);
            require (view.screen().recovery == "A/B: enable PRE2 in the DAW",
                "playback restores the existing PRE2 guidance when it is still relevant");
            result.candidateHostInactive = false; result.prolongedWait = false;
            view.setState (result, true, 1.0f);
            require (!view.screen().guidanceShown && view.screen().title == "BLIND RESULT",
                "a recovered A/B returns to the same RESULT");
            const auto retention = view.screen().resultRetention;
            require (retention == "To keep this result, choose SAVE IMAGE before END."
                && text_style::shownText (retention) == (language == i18n::Language::japanese
                    ? juce::String::fromUTF8 (u8"結果を残すには、ENDの前に「SAVE IMAGE」を押します。")
                    : retention), "live RESULT retains a localized explicit save hint");
            result.trial.revealed = false;
            view.setState (result, true, 1.0f);
            require (view.screen().resultRetention.isEmpty() && !view.screen().saveImageShown,
                "unrevealed live Blind does not disclose a result or save action");
        }
        require (text_style::shownText ("END") == (language == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"終了") : juce::String ("END")),
            "other END controls retain their default localization");
        for (const auto& entry : { std::pair { "align-off", juce::String ("ALIGN OFF") },
                                   std::pair { "save-image", juce::String ("SAVE IMAGE") },
                                   std::pair { "guess-1", juce::String ("1") },
                                   std::pair { "guess-2", juce::String ("2") } })
        {
            auto* action = dynamic_cast<HyphaTextButton*> (button (
                (juce::String ("live-blind-") + entry.first).toRawUTF8()));
            require (action && action->displayedText() == entry.second,
                "BLIND source actions and result save keep literal labels in both languages");
        }
        for (const float level : { 1.0f, 0.616595f })
        for (const bool needsDelayNotice : { false, true })
        {
            live_compare::LiveBlindStatus trial;
            trial.stage = Stage::active;
            trial.trial.played = 3;
            trial.trial.selected = trial.trial.audible = 1;
            trial.contentUnmeasured = needsDelayNotice;
            view.setSize (300, 200);
            view.setGuessing (false);
            view.setState (trial, true, level);
            auto* detail = dynamic_cast<juce::Label*> (view.findChildWithID ("live-blind-text-3"));
            auto* displayedNotice = dynamic_cast<juce::Label*> (view.findChildWithID ("live-blind-notice"));
            require (detail && detail->isVisible() && displayedNotice, "compact single listen has visible END explanation");
            const auto wanted = level < 1.0f ? juce::String ("Lowered 4.2 dB to avoid clipping; END restores it")
                                              : juce::String ("END restores normal level");
            require (detail->getText().contains (wanted) && detail->getFont().getHeight() >= 12.0f,
                "real END explanation and lowered amount are readable in compact single listen");
            const auto detailArea = detail->getBorderSize().subtractedFrom (detail->getLocalBounds());
            require (text_style::shownWrappedHeight (detail->getText(), detail->getFont(), detailArea.getWidth())
                <= detailArea.getHeight() + 0.5f && button ("live-blind-source-1")->getHeight() >= 60
                && button ("live-blind-source-2")->getHeight() >= 60, "entire explanation and minimum source cards fit together");
            if (needsDelayNotice)
            {
                const auto notice = juce::String (live_compare_ui::unmeasuredNotice());
                require (displayedNotice->isVisible() && displayedNotice->getText().contains (notice),
                    "compact single listen retains the unmeasured notice beside the END explanation");
            }
        }
        for (auto preset : observatory::sizePresets)
            for (int phase = 0; phase < 11 + static_cast<int> (live_compare::RecoveryReason::loopClockUnavailable); ++phase)
            {
                live_compare::LiveBlindStatus state;
                state.stage = phase == 0 ? Stage::preparing : phase == 1 ? Stage::approval
                    : phase == 7 || phase >= 11 ? Stage::invalidated : phase == 8 ? Stage::finishing
                    : phase >= 9 ? Stage::failed : Stage::active;
                state.waiting = phase == 9 ? live_compare::MatchFailure::outOfRange : live_compare::MatchFailure::invalidPlan;
                state.lowerPostDb = -24.0;
                state.trial.played = phase >= 3 ? 3 : 1;
                state.trial.selected = phase == 2 ? 1 : 2;
                state.trial.audible = phase == 2 ? 0 : 2; // transient POST fallback keeps selected SOURCE 1
                state.trial.revealed = phase >= 4 && phase <= 6;
                state.trial.firstPre = phase == 4;
                state.reason = phase >= 11 ? static_cast<live_compare::RecoveryReason> (phase - 10)
                                          : live_compare::RecoveryReason::none;
                state.observation = phase == 0 ? live_compare::RecoveryReason::loopClockUnavailable : state.reason;
                state.contentHeld = state.reason == live_compare::RecoveryReason::contentChanged;
                state.compensationOff = state.reason == live_compare::RecoveryReason::compensationOff;
                view.setSize (preset.width, preset.height);
                view.setState (state, phase != 8, phase >= 7 ? 0.0631f : 1.0f);
                const auto context = presentation::forEditor (preset.width, preset.height);
                auto* reveal = dynamic_cast<HyphaTextButton*> (button ("live-blind-reveal"));
                auto* end = dynamic_cast<HyphaTextButton*> (button ("live-blind-end"));
                require (reveal && end, "fixed commands remain the actual screen controls");
                const bool checkPixels = phase == 2 || phase == 3 || phase == 8;
                requireFixedLabel (*reveal, "REVEAL", context, checkPixels);
                requireFixedLabel (*end, "END", context, checkPixels);
                require (reveal->isVisible() == (state.stage == Stage::active && !state.trial.revealed)
                    && end->isVisible(), "fixed labels preserve reveal-phase visibility and the exit command");
                require (text_style::shownText (reveal->getTooltip()) == i18n::tr ("Reveal the sources without an answer")
                    && text_style::shownText (end->getTitle()) == i18n::tr ("End and restore normal level"),
                    "fixed labels retain localized instructions and tooltips");
                if (phase == 0)
                    require (dynamic_cast<juce::Label*> (view.findChildWithID ("live-blind-text-2"))->getText().isEmpty(),
                             "initial preparation and short checks are quiet");
                if (state.observation == live_compare::RecoveryReason::loopTooShort
                    || state.observation == live_compare::RecoveryReason::loopClockUnavailable)
                    require (live_compare_ui::blindRecovery (state, phase != 0).action
                                 == live_compare_ui::RecoveryAction::none,
                             "unprovable loop does not request LOOP off or promise automatic recovery");
                require (! button ("live-blind-end")->isEnabled() == (phase == 8), "END receipt controls availability");
                require (view.findChildWithID ("live-blind-answer") == nullptr, "no unused preference collection");
                if (phase == 8)
                    require (! view.screen().endExplanation.startsWith ("END"),
                             "while ending, the unlit END is not told as a thing still to press");
                if (phase == 2)
                {
                    require (!button ("live-blind-reveal")->isEnabled(), "one source cannot reveal");
                    require (button ("live-blind-source-1")->getToggleState()
                        && button ("live-blind-source-1")->isEnabled(), "a missing output receipt never erases the selected source button");
                }
                if (phase == 3) require (button ("live-blind-reveal")->isEnabled(), "both sources can reveal");
                if (phase >= 9) require (! button ("live-blind-source-1")->isVisible()
                    && ! button ("live-blind-reveal")->isVisible() && button ("live-blind-end")->isEnabled(),
                    "failed MATCH offers END, never source selection or reveal");
                for (int i = 0; i < view.getNumChildComponents(); ++i)
                {
                    auto* child = view.getChildComponent (i);
                    if (! child->isVisible()) continue;
                    require (view.getLocalBounds().contains (child->getBounds()) && ! child->getBounds().isEmpty(),
                             "every control stays in the editor");
                    for (int j = i + 1; j < view.getNumChildComponents(); ++j)
                        require (! view.getChildComponent (j)->isVisible()
                            || ! child->getBounds().intersects (view.getChildComponent (j)->getBounds()), "no overlap");
                    if (auto* action = dynamic_cast<juce::TextButton*> (child))
                    {
                        const auto font = labelFont (presentation::forEditor (preset.width, preset.height), typography::TextRole::action);
                        const auto* hyphaAction = dynamic_cast<HyphaTextButton*> (action);
                        const auto shown = hyphaAction ? hyphaAction->displayedText()
                                                       : text_style::shownText (action->getButtonText());
                        const auto textWidth = text_style::shownWidth (font, shown, text_style::LabelPolicy::fixed);
                        if (textWidth > action->getWidth() - 12)
                            std::cerr << "Action fit: " << action->getComponentID() << " text=" << shown
                                      << " width=" << textWidth << " available=" << action->getWidth() - 12
                                      << " preset=" << preset.width << "x" << preset.height << " phase=" << phase << '\n';
                        require (textWidth <= action->getWidth() - 12, "action fits whole");
                        if (phase == 2 || phase == 3)
                            require (! action->getTitle().contains ("PRE") && ! action->getTitle().contains ("POST"),
                                     "anonymous titles never disclose the mapping");
                    }
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                    {
                        const auto bounds = label->getBorderSize().subtractedFrom (label->getLocalBounds());
                        const auto needed = shownLabelHeight (*label);
                        if (needed > bounds.getHeight()) std::cerr << preset.width << " phase " << phase
                            << ' ' << text_style::shownText (label->getText()) << '\n';
                        require (needed <= bounds.getHeight(), "instruction fits without truncation");
                    }
                }
                if (preview.isNotEmpty())
                {
                    const auto file = juce::File (preview).getChildFile ("live-blind-"
                        + juce::String (static_cast<int> (language)) + "-" + juce::String (phase)
                        + "-" + juce::String (preset.width) + ".png");
                    auto stream = file.createOutputStream();
                    require (stream != nullptr, "preview file opens");
                    require (stream->setPosition (0) && stream->truncate().wasOk(), "preview replaces prior pixels");
                    require (juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), *stream),
                             "preview written");
                }
                // Every shown control is pressed and reached by Tab at each display scale (2026-10-18).
                editor_reachability::checkAtDisplayScales (view, [&] (float scale, const juce::String& problem)
                {
                    std::cerr << "LIVE BLIND @" << scale << ": " << problem << '\n';
                    require (false, "every LIVE BLIND control is reachable at every display scale");
                });
                ++cases;
            }
    }
    std::cout << "Live Blind UI: PASS " << cases << " language/size/state cases\n";
}
}

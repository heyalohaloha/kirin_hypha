#pragma once

// Included only by HyphaRunSummary.cpp, inside its anonymous namespace.
// 最新の回を 1 枚で大きく出す。主の値は M の最大（回ごとの LUFS-I は測定に無いので出さない）。
// どの大きさでも値に単位の見出しを添え、前の回はこの下の行に置く。
void paintLatest (juce::Graphics& g, juce::Rectangle<int> panel, const Summary& run, double sampleRate,
                  presentation::Context presentation, const KirinMeterSession* meter, readout_reason::Regions* reasons)
{
    g.setColour (COL_SPECTRUM_POST.withAlpha (0.09f));
    g.fillRoundedRectangle (panel.toFloat(), 4.0f);
    g.setColour (COL_SPECTRUM_POST);
    g.fillRoundedRectangle (panel.toFloat().removeFromLeft (3.0f), 1.5f);
    auto room = panel.withTrimmedLeft (10).reduced (4, 2);

    const auto caption = labelFont (presentation, typography::TextRole::metricLabel,
                                    typography::Composition::information);
    const auto captionLine = juce::roundToInt (std::ceil (caption.getHeight())) + 2;
    const auto say = [&] (const juce::String& text, juce::Rectangle<int> at, juce::Colour ink,
                          juce::Justification align = juce::Justification::centredLeft)
    {
        g.setColour (ink);
        g.setFont (labelFont (caption, caption.getHeight()));
        text_style::drawText (g, text, at, align);
    };
    const bool wide = room.getWidth() >= 500;
    auto facts = wide ? room.removeFromRight (room.getWidth() * 3 / 5)
                      : room.removeFromBottom (juce::jlimit (30, 52, room.getHeight() * 2 / 5));

    say ("RUN " + juce::String (run.runId) + " *", room.removeFromTop (captionLine), COL_LED_BLUE);
    say (i18n::tr ("M MAX  LUFS"), room.removeFromTop (captionLine), COL_TEXT_SECONDARY);
    const auto base = monoFont (presentation, typography::TextRole::primaryValue,
                                typography::Composition::information);
    const auto height = juce::jlimit (18.0f, 72.0f, static_cast<float> (room.getHeight()) * 0.92f);
    if (reasons && ! run.momentary.available) reasons->note (room, "No valid momentary range in this run.");
    g.setColour (COL_SPECTRUM_POST);
    g.setFont (labelFont (base, height));
    text_style::drawText (g, run.momentary.available ? number (run.momentary.maximum) : juce::String ("---"),
                          room, juce::Justification::centredLeft, false);

    const bool stereo = channel_clip::count (meter) == 2u;
    const std::array<juce::String, 3> names { i18n::tr ("TP MAX  dBTP"), i18n::tr ("LENGTH"),
                                              i18n::tr (stereo ? "CLIP EVENTS  L / R" : "CLIP EVENTS") };
    const std::array<juce::String, 3> values {
        run.truePeakAvailable ? number (run.maximumTruePeak) : juce::String ("---"),
        durationText (run, sampleRate), clipColumnText (run.clipEvents, meter) };
    const std::array<juce::Colour, 3> inks { COL_FLORA_BR, COL_NORMAL,
        channel_clip::total (run.clipEvents, meter) > 0 ? COL_SPECTRUM_POST : COL_NORMAL };
    const auto readout = monoFont (presentation, typography::TextRole::readout,
                                   typography::Composition::information);
    const auto cellWidth = facts.getWidth() / 3;
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        auto cell = facts.removeFromLeft (cellWidth).reduced (2, 0);
        const auto valueHeight = juce::jlimit (readout.getHeight(), readout.getHeight() * 2.0f,
                                               static_cast<float> (cell.getHeight() - captionLine) * 0.6f);
        cell = cell.withSizeKeepingCentre (cell.getWidth(), juce::jmin (cell.getHeight(),
                                           captionLine + juce::roundToInt (valueHeight) + 4));
        auto name = names[i];
        if (i == 2 && text_style::shownWidth (caption, name) > static_cast<float> (cell.getWidth()))
            name = "CLIP";
        say (name, cell.removeFromTop (captionLine), COL_TEXT_SECONDARY);
        if (i == 0 && reasons && ! run.truePeakAvailable)
            reasons->note (cell, "No valid true-peak observation in this run.");
        g.setColour (inks[i]);
        g.setFont (labelFont (readout, valueHeight));
        text_style::drawText (g, values[i], cell, juce::Justification::centredLeft, false);
    }
}

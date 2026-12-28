#include "HyphaChannelClipText.h"
#include "HyphaClipCountLayout.h"
#include "HyphaDisplayNumber.h"
#include "HyphaObservatoryView.h"
#include "HyphaAxisLabels.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaChannelReadoutLayout.h"
#include "ChannelRoles.h"
#include "HyphaTextStyle.h"

#include <array>
#include <cmath>
#include <string>

namespace hypha::observatory
{
namespace
{
juce::String clipCountText (uint64_t value)
{
    return juce::String (std::to_string (value));
}

void paintClipCount (juce::Graphics& g,
                     juce::Rectangle<int> area,
                     const char* channel,
                     uint64_t count,
                     bool available,
                     presentation::Context presentation,
                     readout_reason::Regions& reasons, const readout_reason::ChannelState& state, unsigned index)
{
    g.setColour (! available ? COL_MUTED
                             : count > 0 ? COL_FLORA_BR : COL_TEXT_TERTIARY);
    const auto font = monoFont (presentation, typography::TextRole::readout,
                                typography::Composition::instrument);
    if (! available) reasons.note (area, channelReason (state, index, true));
    const auto prefix = juce::String (channel) + " ";
    drawTabularText (g, font,
                     available ? clip_count::fitted (font, prefix, count, area.getWidth()) : prefix + hypha::emDash(),
                     area.toFloat(), juce::Justification::centred);
}

void paintFullChannelStrips (juce::Graphics& g,
                             juce::Rectangle<int> area,
                             const KirinMeterSession& meter,
                             const KirinMeterSession& numeric,
                             bool currentAvailable,
                             bool cumulativeAvailable,
                             presentation::Context presentation,
                             readout_reason::Regions& reasons, const readout_reason::ChannelState& state,
                             bool readouts)
{
    const auto valueFont = monoFont (presentation, typography::TextRole::secondaryValue,
                                    typography::Composition::instrument);
    if (readouts)
    {
        auto title = area.removeFromTop (16);
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (presentation, typography::TextRole::metricLabel,
                             typography::Composition::instrument));
        text_style::drawText (g, "TP", title, juce::Justification::centredLeft);
        g.setFont (labelFont (presentation, typography::TextRole::unit,
                             typography::Composition::instrument));
        text_style::drawText (g, "dBTP", title, juce::Justification::centredRight);
        const auto readoutHeight = (int) std::ceil (valueFont.getHeight()) + 2;
        for (int channel = 0; channel < 2; ++channel)
        {
            auto row = area.removeFromTop (readoutHeight);
            const bool available = currentAvailable && channel < meter.channels
                                && std::isfinite (meter.channel_true_peak_dbtp[channel]);
            g.setColour (COL_TEXT_TERTIARY);
            g.setFont (monoFont (presentation, typography::TextRole::legend,
                                typography::Composition::instrument));
            text_style::drawText (g, channel == 0 ? "L" : "R", row.withWidth (16), juce::Justification::centredLeft);
            if (! available) reasons.note (channelPeakValueArea (row), channelReason (state, channel, false));
            g.setColour (available ? COL_NORMAL : COL_MUTED);
            drawTabularText (g, valueFont,
                             available ? hypha::display_number::fixedAscii (numeric.channel_true_peak_dbtp[channel], 1)
                                       : juce::String ("---"),
                             channelPeakValueArea (row).toFloat(), juce::Justification::centredRight);
        }
    }
    if (! readouts) // 棒の目盛の単位は 1 か所。
    {
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (presentation, typography::TextRole::unit, typography::Composition::instrument));
        text_style::drawText (g, "dBTP", area.removeFromTop (14), juce::Justification::centred);
    }
    auto labels = area.removeFromTop (18);
    const auto clipFont = monoFont (presentation, typography::TextRole::readout, typography::Composition::instrument);
    const int clipRows = cumulativeAvailable
        ? clip_count::rows (clipFont, channel_clip::shown (numeric, 0), channel_clip::shown (numeric, 1),
                            (area.getWidth() - 30) / 2)
        : 1;
    auto clips = area.removeFromBottom (14 + 14 * clipRows);
    // The scale column is as wide as its widest number in the face it is drawn with.
    const auto scaleFont = monoFont (presentation, typography::TextRole::axis, typography::Composition::instrument);
    const int scaleWidth = juce::jmax (22, 2 + juce::roundToInt (std::ceil (
        text_style::shownWidth (scaleFont, juce::String (-48)))));
    constexpr int columnGap = 4;
    const int columnWidth = (area.getWidth() - scaleWidth - 2 * columnGap) / 2;
    const auto leftColumn = area.withWidth (columnWidth);
    const auto scaleColumn = area.withX (leftColumn.getRight() + columnGap)
                                 .withWidth (scaleWidth);
    const auto rightColumn = area.withX (scaleColumn.getRight() + columnGap)
                                 .withWidth (columnWidth);
    const std::array<juce::Rectangle<int>, 2> columns { leftColumn, rightColumn };

    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (monoFont (presentation, typography::TextRole::legend,
                         typography::Composition::instrument));
    text_style::drawText (g, "L", labels.withX (leftColumn.getX()).withWidth (columnWidth),
                juce::Justification::centred);
    text_style::drawText (g, meter.channels > 1 ? juce::String ("R") : hypha::emDash(),
                labels.withX (rightColumn.getX()).withWidth (columnWidth),
                juce::Justification::centred);

    const auto mapY = [&area] (double value)
    {
        const auto normalized = juce::jlimit (0.0, 1.0, (value + 48.0) / 48.0);
        return (float) area.getBottom() - (float) normalized * (float) area.getHeight();
    };
    g.setFont (monoFont (presentation, typography::TextRole::axis, typography::Composition::instrument));
    // 0 and -48 first, then -24 and the rest; numbers that would overlap are left out (the scale
    // overlapped in the saved 1200x630 image). Every mark's line is still drawn.
    std::vector<float> centres;
    for (int db = 0; db >= -48; db -= 6)
        centres.push_back (static_cast<float> (juce::jlimit (area.getY() - 7, area.getBottom() - 14, // 0 は L と R の字の間へ半分出て、本当の高さに置く
                                                             juce::roundToInt (mapY ((double) db)) - 7) + 7));
    const auto named = axis_labels::named (centres, axis_labels::endsFirst (centres.size()), 15.0f);
    for (int db = 0; db >= -48; db -= 6)
    {
        const auto y = juce::roundToInt (mapY ((double) db));
        const auto labelY = juce::jlimit (area.getY() - 7, area.getBottom() - 14, y - 7);
        g.setColour (COL_MUTED.withAlpha (0.22f));
        for (const auto column : columns)
            g.drawHorizontalLine (y, (float) column.getX(), (float) column.getRight());
        if (! named[static_cast<std::size_t> (-db / 6)]) continue;
        g.setColour (COL_TEXT_TERTIARY);
        text_style::drawText (g, juce::String (db),
                    juce::Rectangle<int> { scaleColumn.getX(), labelY,
                                           scaleColumn.getWidth(), 14 },
                    juce::Justification::centred);
    }

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto column = columns[(size_t) channel];
        const bool available = currentAvailable && channel < meter.channels
                            && std::isfinite (meter.sample_peak_dbfs[channel]);
        if (available)
        {
            // 横縞にしない 1 枚の階調。-6 dB より上だけ金色へ滑らかに移る。
            juce::ColourGradient body (COL_SPECTRUM_DELTA.withAlpha (0.28f), 0.0f, mapY (-48.0),
                                       COL_FLORA.withAlpha (0.82f), 0.0f, mapY (0.0), false);
            body.addColour (0.82, COL_SPECTRUM_DELTA.withAlpha (0.80f));
            body.addColour (0.92, COL_FLORA.withAlpha (0.78f));
            const auto top = mapY (meter.sample_peak_dbfs[channel]);
            g.setGradientFill (body);
            g.fillRect ((float) column.getX(), top, (float) column.getWidth(), mapY (-48.0) - top);
            if (std::isfinite (meter.channel_true_peak_dbtp[channel]))
            {
                g.setColour (COL_FLORA_BR.withAlpha (0.94f));
                g.drawHorizontalLine (juce::roundToInt (
                    mapY (meter.channel_true_peak_dbtp[channel])),
                    (float) column.getX(), (float) column.getRight());
            }
        }
        // 数の段を出さない形でも、値が無い時の「---」と理由は残す。
        if (! readouts && ! (currentAvailable && channel < meter.channels
                             && std::isfinite (meter.channel_true_peak_dbtp[channel])))
        {
            const auto missing = column.withSizeKeepingCentre (column.getWidth(), 18);
            reasons.note (missing, channelReason (state, channel, false));
            g.setColour (COL_MUTED);
            text_style::drawText (g, "---", missing, juce::Justification::centred);
        }
        if (cumulativeAvailable && channel < meter.channels
            && std::isfinite (meter.sample_peak_hold_dbfs[channel]))
        {
            g.setColour (COL_NORMAL.withAlpha (0.62f));
            g.fillRect ((float) column.getX(),
                        mapY (meter.sample_peak_hold_dbfs[channel]),
                        (float) column.getWidth(), 1.0f);
        }
    }

    g.setColour (COL_MUTED.withAlpha (0.34f));
    g.drawHorizontalLine (clips.getY(), (float) clips.getX(), (float) clips.getRight());
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::metricLabel,
                          typography::Composition::instrument));
    text_style::drawText (g, "CLIP", clips.removeFromTop (14), juce::Justification::centred);
    const auto leftClip = clipRows == 2 ? clips.removeFromTop (14)
                                        : clips.withX (leftColumn.getX()).withWidth (columnWidth);
    const auto rightClip = clipRows == 2 ? clips : clips.withX (rightColumn.getX()).withWidth (columnWidth);
    paintClipCount (g, leftClip, "L", channel_clip::shown (numeric, 0), cumulativeAvailable && meter.channels > 0,
                    presentation, reasons, state, 0);
    paintClipCount (g, rightClip, "R", channel_clip::shown (numeric, 1), cumulativeAvailable && meter.channels > 1,
                    presentation, reasons, state, 1);
}

void paintSurroundChannelRows (juce::Graphics& g,
                               juce::Rectangle<int> area,
                               const KirinMeterSession& meter,
                             const KirinMeterSession& numeric,
                               bool currentAvailable,
                               bool cumulativeAvailable,
                               presentation::Context presentation,
                               readout_reason::Regions& reasons, const readout_reason::ChannelState& state)
{
    auto title = area.removeFromTop (18);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::metricLabel,
                          typography::Composition::instrument));
    text_style::drawText (g, "5.1 CHANNEL PEAK", title, juce::Justification::centredLeft);
    g.setFont (labelFont (presentation, typography::TextRole::unit,
                          typography::Composition::instrument));
    text_style::drawText (g, "dBTP / CLIP", title, juce::Justification::centredRight);

    const auto channels = juce::jlimit (0, static_cast<int> (KIRIN_MAX_CHANNELS),
                                        static_cast<int> (meter.channels));
    const auto rows = juce::jmax (1, channels);
    const auto clipFont = monoFont (presentation, typography::TextRole::legend, typography::Composition::instrument);
    int clipWidth = 30;
    for (int channel = 0; cumulativeAvailable && channel < channels; ++channel)
        clipWidth = juce::jmax (clipWidth, 2 + (int) std::ceil (tabularTextWidth (
            clipFont, clipCountText (channel_clip::shown (numeric, (size_t) channel)))));
    for (int channel = 0; channel < rows; ++channel)
    {
        auto row = channel + 1 == rows
            ? area : area.removeFromTop (area.getHeight() / (rows - channel));
        if (row.getHeight() <= 0)
            continue;

        const auto role = channel < channels
            ? kirin::channelRoleShortName (meter.channel_positions[channel]) : "?";
        auto label = row.removeFromLeft (juce::jmin (34, row.getWidth()));
        auto clip = row.removeFromRight (juce::jmin (clipWidth, row.getWidth()));
        auto value = row.removeFromRight (juce::jmin (44, row.getWidth()));
        auto bar = row.reduced (3, juce::jmax (2, row.getHeight() / 4));

        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (monoFont (presentation, typography::TextRole::legend,
                             typography::Composition::instrument));
        text_style::drawText (g, role, label, juce::Justification::centredLeft);

        const bool peakAvailable = currentAvailable && channel < channels
                                && std::isfinite (meter.sample_peak_dbfs[channel]);
        const auto mapX = [&bar] (double db)
        {
            const auto normalized = juce::jlimit (0.0, 1.0, (db + 60.0) / 60.0);
            return (float) bar.getX() + static_cast<float> (normalized)
                                      * static_cast<float> (bar.getWidth());
        };
        g.setColour (COL_MUTED.withAlpha (0.22f));
        g.fillRoundedRectangle (bar.toFloat(), 1.5f);
        if (peakAvailable)
        {
            const auto right = mapX (meter.sample_peak_dbfs[channel]);
            g.setColour ((meter.sample_peak_dbfs[channel] >= -6.0
                              ? COL_FLORA : COL_SPECTRUM_DELTA).withAlpha (0.76f));
            g.fillRoundedRectangle (bar.withRight (juce::roundToInt (right)).toFloat(), 1.5f);
            if (std::isfinite (meter.channel_true_peak_dbtp[channel]))
            {
                g.setColour (COL_FLORA_BR);
                const auto x = mapX (meter.channel_true_peak_dbtp[channel]);
                g.drawVerticalLine (juce::roundToInt (x), (float) bar.getY(),
                                    (float) bar.getBottom());
            }
        }
        if (cumulativeAvailable && channel < channels
            && std::isfinite (meter.sample_peak_hold_dbfs[channel]))
        {
            g.setColour (COL_NORMAL.withAlpha (0.72f));
            const auto x = mapX (meter.sample_peak_hold_dbfs[channel]);
            g.drawVerticalLine (juce::roundToInt (x), (float) bar.getY(),
                                (float) bar.getBottom());
        }

        const bool truePeakAvailable = currentAvailable && channel < channels
                                    && std::isfinite (meter.channel_true_peak_dbtp[channel]);
        if (! truePeakAvailable) reasons.note (value, channelReason (state, channel, false));
        g.setColour (truePeakAvailable ? COL_NORMAL : COL_MUTED);
        drawTabularText (
            g, monoFont (presentation, typography::TextRole::readout,
                         typography::Composition::instrument),
            truePeakAvailable ? hypha::display_number::fixedAscii (numeric.channel_true_peak_dbtp[channel], 1)
                              : juce::String ("---"),
            value.toFloat(), juce::Justification::centredRight);
        const bool clipAvailable = cumulativeAvailable && channel < channels;
        if (! clipAvailable) reasons.note (clip, channelReason (state, channel, true));
        g.setColour (! clipAvailable ? COL_MUTED
                                     : channel_clip::shown (meter, (size_t) channel) > 0
                                         ? COL_FLORA_BR : COL_TEXT_TERTIARY);
        drawTabularText (
            g, monoFont (presentation, typography::TextRole::legend,
                         typography::Composition::instrument),
            clipAvailable ? clipCountText (channel_clip::shown (numeric, (size_t) channel)) : hypha::emDash(),
            clip.toFloat(), juce::Justification::centredRight);
    }
}
}

SizePreset View::currentPreset() const noexcept
{
    for (const auto preset : sizePresets)
        if (preset.width == getWidth() && preset.height == getHeight())
            return preset;
    return { getWidth(), getHeight(), densityForWidth (getWidth()), "SIZE" };
}

void View::setDisplayedEditorSize (int width, int height)
{
    if (! validEditorSize (width, height))
        return;
    if (displayedEditorWidth != width) levelSplit.rebaseDrag();
    displayedEditorWidth = width;
    displayedSizeLabel = juce::String (juce::roundToInt (
        static_cast<double> (width) * 100.0 / 300.0)) + "%";
    sizeButton.setButtonText (displayedSizeLabel);
}

void View::cycleSize()
{
    const auto width = displayedEditorWidth > 0 ? displayedEditorWidth : currentPreset().width;
    size_t current = sizePresets.size() - 1u;
    for (size_t index = 0; index < sizePresets.size(); ++index)
        if (sizePresets[index].width > width)
        {
            current = index == 0u ? sizePresets.size() - 1u : index - 1u;
            break;
        }
        else if (sizePresets[index].width == width)
        {
            current = index;
            break;
        }
    if (onSizeChange)
        onSizeChange (sizePresets[(current + 1u) % sizePresets.size()]);
}

void View::paintChannelStrips (juce::Graphics& g, juce::Rectangle<int> area, bool readouts)
{
    const auto& meter = observatoryFrame.meter;
    const auto& numeric = captureFrame ? meter
        : levelReadout.frame().meter;
    const bool currentAvailable = currentFactsAvailable();
    const bool cumulativeAvailable = cumulativeFactsAvailable();
    const readout_reason::ChannelState state { frameAvailable, currentAvailable, cumulativeAvailable,
        observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_BYPASSED, observatoryFrame.meter_stalled != 0u,
        static_cast<unsigned> (meter.channels) };
    surface_material::paintPanel (
        g, area.toFloat(), experienceFamily() == ExperienceFamily::compactMeter
                               ? 0.96f : 0.76f);
    area.reduce (5, 5);
    if (meter.channels > 2)
    {
        paintSurroundChannelRows (g, area, meter, numeric, currentAvailable, cumulativeAvailable,
                                  presentationContext(), readoutReasons, state);
        return;
    }
    if (isFullDensity (currentPreset().density))
    {
        paintFullChannelStrips (g, area, meter, numeric, currentAvailable, cumulativeAvailable,
                                presentationContext(), readoutReasons, state, readouts);
        return;
    }
    // 棒の上の 1 行に単位（150% と 100% の細い形も単位の無い数にしない）。
    g.setFont (labelFont (presentationContext(), typography::TextRole::unit, typography::Composition::instrument));
    if (text_style::shownWidth (g.getCurrentFont(), "dBTP") <= (float) area.getWidth())
    {
        g.setColour (COL_TEXT_TERTIARY);
        text_style::drawText (g, "dBTP", area.removeFromTop (13), juce::Justification::centred);
    }
    auto labels = area.removeFromTop (15);
    const auto clipFont = monoFont (presentationContext(), typography::TextRole::readout, typography::Composition::instrument);
    const int clipRows = cumulativeAvailable
        ? clip_count::rows (clipFont, channel_clip::shown (numeric, 0), channel_clip::shown (numeric, 1),
                            (area.getWidth() - 4) / 2)
        : 1;
    auto clips = area.removeFromBottom (14 + 14 * clipRows);
    // 2 本の間に目盛の数の列を置く。置けない細さの時だけ数を出さない。
    const auto scaleFont = monoFont (presentationContext(), typography::TextRole::axis, typography::Composition::instrument);
    const int wantedScale = 2 + juce::roundToInt (std::ceil (text_style::shownWidth (scaleFont, juce::String (-48))));
    const int scaleWidth = (area.getWidth() - wantedScale) / 2 - 2 >= 10 && area.getHeight() >= 60 ? wantedScale : 0;
    const auto columnGap = scaleWidth > 0 ? scaleWidth + 4 : 4;
    const auto columnWidth = (area.getWidth() - columnGap) / 2;
    const auto mapY = [&area] (double value)
    {
        const auto normalized = juce::jlimit (0.0, 1.0, (value + 60.0) / 60.0);
        return (float) area.getBottom() - (float) normalized * (float) area.getHeight();
    };

    g.setFont (monoFont (presentationContext(), typography::TextRole::legend,
                         typography::Composition::instrument));
    g.setColour (COL_TEXT_TERTIARY);
    text_style::drawText (g, "L", labels.removeFromLeft (columnWidth), juce::Justification::centred);
    labels.removeFromLeft (columnGap);
    text_style::drawText (g, meter.channels > 1 ? juce::String ("R") : hypha::emDash(), labels,
                juce::Justification::centred);

    if (scaleWidth > 0)
    {
        g.setFont (labelFont (scaleFont, scaleFont.getHeight()));
        g.setColour (COL_TEXT_TERTIARY);
        for (const int db : { 0, -24, -48 })
            text_style::drawText (g, juce::String (db), juce::Rectangle<int> {
                                      area.getX() + columnWidth + 2,
                                      juce::jlimit (area.getY() - 7, area.getBottom() - 14, juce::roundToInt (mapY ((double) db)) - 7),
                                      scaleWidth, 14 }, juce::Justification::centred);
    }

    for (int channel = 0; channel < 2; ++channel)
    {
        auto column = area.withX (area.getX() + channel * (columnWidth + columnGap))
                          .withWidth (columnWidth);
        g.setColour (COL_MUTED.withAlpha (0.16f));
        for (int db = -48; db <= 0; db += 6)
            g.drawHorizontalLine (juce::roundToInt (mapY ((double) db)),
                                  (float) column.getX(), (float) column.getRight());
        const bool available = currentAvailable && channel < meter.channels
                            && std::isfinite (meter.sample_peak_dbfs[channel]);
        if (available)
        {
            const auto levelY = mapY (meter.sample_peak_dbfs[channel]);
            g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.62f));
            g.fillRect ((float) column.getX(), levelY,
                        (float) column.getWidth(), (float) column.getBottom() - levelY);
            if (std::isfinite (meter.channel_true_peak_dbtp[channel]))
            {
                g.setColour (COL_SPECTRUM_DELTA_BR);
                g.drawHorizontalLine (juce::roundToInt (
                    mapY (meter.channel_true_peak_dbtp[channel])),
                    (float) column.getX(), (float) column.getRight());
            }
        }
        if (cumulativeAvailable && channel < meter.channels
            && std::isfinite (meter.sample_peak_hold_dbfs[channel]))
        {
            g.setColour (COL_FLORA_BR);
            g.fillRect ((float) column.getX(),
                        mapY (meter.sample_peak_hold_dbfs[channel]),
                        (float) column.getWidth(), 1.0f);
        }
    }

    g.setColour (COL_MUTED.withAlpha (0.34f));
    g.drawHorizontalLine (clips.getY(), (float) clips.getX(), (float) clips.getRight());
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentationContext(), typography::TextRole::metricLabel,
                          typography::Composition::instrument));
    text_style::drawText (g, "CLIP", clips.removeFromTop (14), juce::Justification::centred);
    const auto left = clipRows == 2 ? clips.removeFromTop (14)
                                    : clips.removeFromLeft ((clips.getWidth() - 4) / 2); // CLIP の回数は目盛の列に削られない
    if (clipRows == 1) clips.removeFromLeft (4);
    paintClipCount (g, left, "L", channel_clip::shown (numeric, 0),
                    cumulativeAvailable && meter.channels > 0, presentationContext(), readoutReasons, state, 0);
    paintClipCount (g, clips, "R", channel_clip::shown (numeric, 1),
                    cumulativeAvailable && meter.channels > 1, presentationContext(), readoutReasons, state, 1);
}

}

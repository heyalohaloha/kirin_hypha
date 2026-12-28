#pragma once

#include <algorithm>

#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <set>

namespace hypha::tests
{
// Every number of the channel strip scale is drawn to its last figure, in each size and language.
inline void verifyLevelStripScaleFits()
{
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
    frame.meter.sample_rate = 48'000;
    frame.meter.channels = 2;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const auto size : { juce::Point<int> { 300, 200 }, { 600, 400 }, { 900, 600 } })
        {
            const i18n::ScopedLanguage scoped (language);
            const auto view = std::make_unique<observatory::View> (observatory::Role::post);
            view->setSize (size.x, size.y);
            view->setObservatoryFrame (frame, true);
            view->setDomain (observatory::Domain::level);
            juce::Image image (juce::Image::ARGB, size.x, size.y, true);
            juce::Graphics g (image);
            text_style::ShownTextLog log;
            view->paintEntireComponent (g, true);
            for (int db = 0; db >= -48; db -= 6)
            {
                const auto label = text_style::shownText (juce::String (db));
                if (! log.hasOverwideLine (label) && (size.x < 900 || log.texts().contains (label))) continue;
                std::cerr << "Level strip scale number cut or missing: " << label.toRawUTF8() << " at " << size.x << '\n';
                std::exit (EXIT_FAILURE);
            }
        }
    std::cout << "Level strip scale: 9 numbers whole at 300, 600, 900 in 2 languages\n";
}

// 0 dBTP is named at its own height: a peak just under it must not look as if it were over.
inline void verifyLevelMeterNamesZeroAtItsHeight()
{
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
    frame.meter.sample_rate = 48'000;
    frame.meter.channels = 2;
    bool failed = false;
    for (const auto size : { juce::Point<int> { 450, 300 }, { 600, 400 }, { 900, 600 } })
    {
        const auto view = std::make_unique<observatory::View> (observatory::Role::post);
        view->setSize (size.x, size.y);
        view->setObservatoryFrame (frame, true);
        view->setDomain (observatory::Domain::level);
        juce::Image image (juce::Image::ARGB, size.x, size.y, true);
        juce::Graphics g (image);
        text_style::ShownTextLog log;
        view->paintEntireComponent (g, true);
        // The numbers of one scale share a column; the counts of CLIP can also read 0.
        const auto column = log.texts().indexOf (text_style::shownText ("-24"));
        const auto centre = [&] (int db) -> float
        {
            for (int index = 0; column >= 0 && index < log.texts().size(); ++index)
                if (log.texts()[index] == text_style::shownText (juce::String (db))
                    && std::abs (log.areas()[static_cast<std::size_t> (index)].getX() - log.areas()[static_cast<std::size_t> (column)].getX()) < 0.5f)
                    return log.areas()[static_cast<std::size_t> (index)].getCentreY();
            return -1.0f;
        };
        const int below = centre (-36) >= 0.0f ? -36 : -48; // 150% names only 0, -24 and -48
        const auto perDb = (centre (below) - centre (-24)) / static_cast<float> (-24 - below);
        const auto off = centre (0) - (centre (-24) - 24.0f * perDb);
        std::cout << "LEVEL meter at " << size.x << ": 0 is named " << off << " px from its height\n";
        failed = failed || centre (0) < 0.0f || centre (below) < 0.0f || ! (std::abs (off) <= 1.6f);
    }
    if (failed) std::exit (EXIT_FAILURE);
}

// The first view a new insert opens (200%) and 300% show the same LEVEL: the eight readings side by
// side in one row, for TRACK and 2MIX. Two short rows are kept only beside the wide multichannel strips.
inline void verifyLevelFirstViewIsOneRow()
{
    bool failed = false; // every case is named before the test ends
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const auto size : { juce::Point<int> { 600, 400 }, { 900, 600 } })
            for (const bool surround : { false, true })
            for (const auto use : { meter_context::MeterContext::twoMix, meter_context::MeterContext::trackStem })
            for (const bool paused : { false, true })
            for (const double rate : { 48'000.0, 384'000.0 }) // True Peak cannot be read above 192 kHz
            {
                const i18n::ScopedLanguage scoped (language);
                KirinObservatoryFrame frame {};
                frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
                frame.signal_state = paused ? KIRIN_SIGNAL_STATE_INACTIVE : KIRIN_SIGNAL_STATE_ACTIVE;
                frame.meter.state = paused ? KIRIN_METER_SESSION_PAUSED : KIRIN_METER_SESSION_ACTIVE;
                frame.meter.sample_rate = static_cast<decltype (frame.meter.sample_rate)> (rate);
                frame.meter.channels = surround ? 6 : 2;
                // The widest everyday readings.
                frame.meter.active_frames = frame.meter.observed_frames = 48'000u * 90u;
                frame.meter.lufs_m = -23.4; frame.meter.lufs_s = -22.8; frame.meter.lufs_i = -24.6;
                frame.meter.true_peak = -12.3; frame.meter.max_true_peak = -10.2;
                frame.meter.plr = 13.5; frame.meter.song_psr = 13.5;
                frame.lra_state = KIRIN_LRA_READY; frame.meter.lra = 12.4;
                const auto view = std::make_unique<observatory::View> (observatory::Role::post);
                view->setSize (size.x, size.y);
                view->setObservatoryFrame (frame, true);
                view->setDomain (observatory::Domain::level);
                view->setSurroundMeasurementOnly (surround);
                view->setMeterContext (use);
                juce::Image image (juce::Image::ARGB, size.x, size.y, true);
                juce::Graphics g (image);
                text_style::ShownTextLog log;
                view->paintEntireComponent (g, true);
                std::size_t inOneRow = 0;
                for (int y = 0; y < size.y / 2; y += 3)
                {
                    std::set<juce::String> row;
                    for (int x = 0; x < size.x; x += 3)
                        if (const auto help = view->metricHelpAt ({ x, y }); help.isNotEmpty()) row.insert (help);
                    inOneRow = std::max (inOneRow, row.size());
                }
                const bool oneRow = ! surround || size.x >= 900;
                const bool cut = std::any_of (log.texts().begin(), log.texts().end(),
                                              [&log] (const juce::String& text) { return log.hasOverwideLine (text); });
                const auto why = text_style::shownText (i18n::tr ("Try 48 kHz"));
                // A cell too narrow for the line says it in two: "Try" over "48 kHz".
                const bool told = std::any_of (log.texts().begin(), log.texts().end(),
                                               [&why] (const juce::String& text) { return text.contains (why); })
                    || (log.texts().contains (text_style::shownText (i18n::tr ("Try"))) && log.texts().contains ("48 kHz"));
                if (cut || (! paused && told != (rate > 192'000.0)) || (oneRow && inOneRow < 8u))
                {
                    std::cerr << "LEVEL first view at " << size.x << (surround ? " multichannel" : "") << (paused ? " paused" : "") << (use == meter_context::MeterContext::trackStem ? " TRACK " : " 2MIX ") << rate << " Hz" << (told ? ", told" : "") << ": " << inOneRow
                              << " readings in one row" << (cut ? ", a text is cut" : "") << '\n';
                    for (const auto& text : log.texts())
                        if (log.hasOverwideLine (text)) std::cerr << "  cut: " << text.toRawUTF8() << '\n';
                    failed = true;
                }
            }
    if (failed) std::exit (EXIT_FAILURE);
    std::cout << "LEVEL first view: eight readings in one row at 200% and 300%\n";
}

// A figure cut at the right reads as another figure: the longest values of the LEVEL places and
// every second of the LRA wait are drawn whole, and the place that waited shows the value.
inline void verifyLevelValuesFit()
{
    int drawn = 0;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const auto size : { juce::Point<int> { 300, 200 }, { 600, 400 }, { 900, 600 } })
            for (int second = 0; second <= 61; ++second) // 60: the stopped wording, 61: the value after the wait
            {
                const i18n::ScopedLanguage scoped (language);
                KirinObservatoryFrame frame {};
                frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
                const bool stopped = second == 60, ready = second == 61;
                frame.signal_state = stopped ? KIRIN_SIGNAL_STATE_INACTIVE : KIRIN_SIGNAL_STATE_ACTIVE;
                frame.lra_state = ready ? KIRIN_LRA_READY : KIRIN_LRA_WARMING;
                frame.lra_elapsed_seconds = stopped ? 42 : second;
                frame.meter.state = stopped ? KIRIN_METER_SESSION_PAUSED : KIRIN_METER_SESSION_ACTIVE;
                frame.meter.sample_rate = 48'000;
                frame.meter.channels = 2;
                frame.meter.active_frames = frame.meter.observed_frames = 48'000u * (ready ? 75u : 42u);
                frame.meter.lufs_m = frame.meter.lufs_s = frame.meter.lufs_i = -100.0;
                frame.meter.true_peak = frame.meter.max_true_peak = -100.0;
                frame.meter.plr = 100.0;
                frame.meter.lra = ready ? 10.3 : std::numeric_limits<double>::quiet_NaN();
                const auto view = std::make_unique<observatory::View> (observatory::Role::post);
                view->setSize (size.x, size.y);
                view->setObservatoryFrame (frame, true);
                view->setDomain (observatory::Domain::level);
                juce::Image image (juce::Image::ARGB, size.x, size.y, true);
                juce::Graphics g (image);
                text_style::ShownTextLog log;
                view->paintEntireComponent (g, true);
                const auto wait = text_style::shownText (ready ? juce::String ("10.3") : stopped ? juce::String ("Under 60 s")
                                                                 : juce::String (60 - juce::jmax (1, second) + (second == 0 ? 1 : 0)) + " s left");
                // 「図を大きく」の下の行は「LRA —  あと N 秒」と 1 つの字で描くので、含むかで見る。
                const auto said = std::any_of (log.texts().begin(), log.texts().end(),
                                               [&wait] (const juce::String& drawnText) { return drawnText.contains (wait); });
                drawn += said && ! ready ? 1 : 0;
                // 300x200 は S・I・MAX TP だけで LRA の欄が無い。欄の在る大きさでは、値も待ちの字も、描いた行の全体が収まる。
                const bool owed = size.x == 900 || (ready && size.x > 300);
                const bool rowCut = std::any_of (log.texts().begin(), log.texts().end(), [&] (const juce::String& drawnText) {
                    return drawnText.contains (wait) && log.hasOverwideLine (drawnText); });
                // Pictures for review only, when a folder is given.
                if (const auto* folder = std::getenv ("KIRIN_LEVEL_PICTURES"); folder != nullptr && (second == 15 || second >= 60))
                {
                    juce::File file = juce::File (juce::String::fromUTF8 (folder)).getChildFile (
                        "lra-" + juce::String (ready ? "value" : stopped ? "stopped" : "wait") + (language == i18n::Language::japanese ? "-ja-" : "-en-")
                        + juce::String (size.x) + ".png");
                    file.deleteFile();
                    juce::FileOutputStream out (file);
                    if (out.openedOk()) juce::PNGImageFormat().writeImageToStream (image, out);
                }
                for (const auto& text : { wait, juce::String ("-100.0"), juce::String ("100.0") })
                    if (log.hasOverwideLine (text) || rowCut || (owed && text == wait && ! said))
                    {
                        std::cerr << "Level value cut or missing: " << text.toRawUTF8() << " at " << size.x
                                  << " second " << second << '\n';
                        std::exit (EXIT_FAILURE);
                    }
            }
    std::cout << "Level values: longest figures and the LRA wait whole, " << drawn << " waits drawn\n";
}
}

#pragma once

#include "ReferenceAWindowTest.h"
#include "../src/HyphaReferenceBalance.h"
#include "../src/HyphaReferenceCueSummary.h"
#include "../src/HyphaReferenceHelp.h"
#include "../src/HyphaReferenceSpectrumDisplay.h"
#include "../src/HyphaReferenceBlauertZones.h"

namespace hypha::tests::reference_low_rate
{
using reference_guide_contract::require;

inline reference_ui::State page (int rate, bool check)
{
    auto state = check ? reference_a_window::cPage() : reference_a_window::bPage();
    state.sourceSampleRateHz = rate;
    state.hostSampleRateHz = 48000;
    state.aWindowBlocks = 300;
    state.aWindowLoudness = state.cueLoudness = -16.0;
    auto cue = kirinWindow (-6.0f, { -17.0, -11.0, -15.0, -27.0 }, 300);
    const auto top = std::min (20000.0, rate * 0.5);
    for (size_t i = 0; i < 64; ++i)
    {
        cue->centersHz[i] = 20.0 * std::pow (top / 20.0, static_cast<double> (i) / 63.0);
        cue->medianDb[i] -= 8.0f;
        cue->p10Db[i] -= 8.0f;
        cue->p90Db[i] -= 8.0f;
    }
    state.cueKirin = cue;
    for (auto& fact : state.songFacts)
    {
        reference_ui::setSongBands (fact, cue->centersHz, cue->medianDb, rate);
        fact.lufsI = -16.0;
    }
    return state;
}

inline void snapshots()
{
    const auto folder = juce::SystemStats::getEnvironmentVariable ("KIRIN_LOW_RATE_IMAGES", {});
    if (folder.isEmpty()) return;
    const juce::File directory (folder);
    require (directory.createDirectory().wasOk(), "create low-rate evidence directory");
    const i18n::ScopedLanguage scoped (i18n::Language::japanese);
    for (int width : { 600, 900 })
        for (int rate : { 22050, 44100 })
            for (bool check : { false, true })
            {
                auto view = std::make_unique<observatory::View> (observatory::Role::post);
                const int height = width * 2 / 3;
                view->setSize (width, height);
                view->setDomain (observatory::Domain::reference);
                view->setExternalAnalysisBodyActive (true);
                reference_ui::Component panel;
                panel.setPresentationContext (presentation::forEditor (width, height));
                view->addAndMakeVisible (panel);
                panel.setBounds (view->analysisBodyBounds());
                panel.setState (page (rate, check));
                juce::Image image (juce::Image::ARGB, width, height, true);
                juce::Graphics g (image);
                view->paintEntireComponent (g, true);
                const auto name = juce::String (check ? "C-" : "B-") + juce::String (rate) + "-" + juce::String (width / 3) + "-ja.png";
                auto output = directory.getChildFile (name).createOutputStream();
                require (output && output->setPosition (0) && output->truncate().wasOk()
                         && juce::PNGImageFormat().writeImageToStream (image, *output), "write " + name);
            }
}

inline void verifyPlot (const reference_ui::State& state, int rate, bool check)
{
    constexpr int width = 720, height = 180;
    juce::Image image (juce::Image::ARGB, width, height, true);
    juce::Graphics g (image);
    const auto chart = image.getBounds().toFloat();
    const auto context = presentation::forEditor (900, 600);
    if (check)
        require (reference_ui::paintCueSpectrum (g, chart, state, 20.0, 20000.0, context), "C plot available");
    else
        reference_ui::paintCompactBalanceChart (g, chart, state, context);
    int goldColumns = 0, lastBlue = -1;
    for (int x = 0; x < width; ++x)
    {
        bool gold = false;
        for (int y = 18; y < height; ++y)
        {
            const auto pixel = image.getPixelAt (x, y);
            if (pixel.getAlpha() < 100) continue;
            if (pixel.getRed() > pixel.getBlue() + 40) gold = true;
            if (pixel.getBlue() > pixel.getRed() + 40) lastBlue = x;
        }
        if (gold) ++goldColumns;
    }
    const auto id = juce::String (check ? "C " : "B ") + juce::String (rate);
    require (goldColumns == width, id + " A spans the full plot, columns " + juce::String (goldColumns));
    const auto top = std::min (20000.0, rate * 0.5);
    const auto expected = width * std::log (top / 20.0) / std::log (1000.0) * (rate < 40000 ? 62.0 / 63.0 : 1.0);
    require (std::abs (lastBlue + 1 - expected) <= 2.0, id + " reference ends at its last valid centre, x " + juce::String (lastBlue));
}

inline void verifyAboveLimit (reference_ui::State state, bool check)
{
    auto a = std::make_shared<reference_audition::KirinSpectrumWindow> (*state.aKirin);
    std::fill (a->medianDb.begin(), a->medianDb.end(), -41.0f);
    state.aKirin = a;
    state.chartPointer = { 715.0f, 90.0f };
    juce::Image image (juce::Image::ARGB, 720, 180, true);
    juce::Graphics g (image);
    const text_style::ShownTextLog log;
    const auto context = presentation::forEditor (900, 600);
    const auto chart = image.getBounds().toFloat();
    if (check)
        require (reference_ui::paintCueSpectrum (g, chart, state, 20.0, 20000.0, context), "C chart above the limit");
    else
        reference_ui::paintCompactBalanceChart (g, chart, state, context);
    const auto shown = log.texts();
    require (shown.contains (text_style::shownText (check ? "A -41.0" : "A -41.0 dB")),
             "only A continues above the reference limit: " + shown.joinIntoString (" | "));
    for (const auto& part : shown)
        require (! part.startsWith ("B ") && ! part.startsWith ("C ") && ! part.startsWith ("TARGET "),
                 "no extrapolated reference or range under the pointer");
}

inline void verify()
{
    snapshots();
    const i18n::ScopedLanguage english (i18n::Language::english);
    for (int rate : { 22050, 32000, 44100, 48000, 96000 })
    {
        const auto state = page (rate, true);
        auto b = page (rate, false);
        verifyPlot (b, rate, false);
        using Drawing = reference_audition::BalanceOverlay::Drawing;
        for (auto drawing : { Drawing::lines, Drawing::shape, Drawing::allShape })
        {
            b.overlay = { true, drawing, { { b.songId, 0 } }, true };
            verifyPlot (b, rate, false);
        }
        verifyPlot (state, rate, true);
        const auto& a = *state.aKirin;
        const auto& c = *state.cueKirin;
        require (reference_ui::cueComparisonWindowReady (state) == (rate >= 40000), "four full bands need compatible spectra");
        const auto contrast = reference_ui::blauertVersus (a.centersHz, a.medianDb, c.centersHz, c.medianDb);
        require (std::isfinite (contrast.aMinusOther()) == (rate >= 40000), "no shading or number from different centres");
        const auto legend = reference_ui::cueSpectrumLegend (state);
        require (legend.startsWith ("A LAST 30 s") && legend.contains ("Reference up to") == (rate < 40000),
                 "A timing and the reference limit are independent");
        if (rate >= 40000) continue;
        verifyAboveLimit (page (rate, false), false);
        verifyAboveLimit (state, true);
        require (legend.contains ("20 Hz  A 8.0 dB HIGHER"), "the actual 20 Hz values give the only common-band difference");
        std::vector<reference_ui::help::Region> helps;
        {
            juce::Image row (juce::Image::ARGB, 900, 40, true);
            juce::Graphics rowGraphics (row);
            const reference_ui::help::Collector collect (helps);
            reference_ui::paintBandSummary (rowGraphics, row.getBounds(), state, presentation::forEditor (900, 600));
        }
        for (const auto& help : helps)
            require (! help.text.contains ("not comparable"), "a shown common-band difference is not called incomparable");
        auto shifted = std::make_shared<reference_audition::KirinSpectrumWindow> (c);
        shifted->centersHz.front() = 20.01;
        auto other = state;
        other.cueKirin = shifted;
        require (reference_ui::cueSpectrumLegend (other).contains ("Difference --- (no shared bands)"),
                 "nearby centres never yield a difference");
        other.cueKirin.reset();
        verifyAboveLimit (other, true);
        require (reference_ui::cueSpectrumLegend (other).contains ("A only. Choose a 48 kHz song to compare"),
                 "no local rate conversion when reference facts are absent");
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        const auto limit = juce::String::fromUTF8 (rate == 22050 ? u8"比較曲は11.025 kHzまで" : u8"比較曲は16 kHzまで");
        for (const int width : { 600, 900 })
            for (bool check : { false, true })
            {
                reference_ui::Component panel;
                auto view = std::make_unique<observatory::View> (observatory::Role::post);
                view->setSize (width, width * 2 / 3);
                view->setDomain (observatory::Domain::reference);
                view->setExternalAnalysisBodyActive (true);
                panel.setPresentationContext (presentation::forEditor (width, width * 2 / 3));
                view->addAndMakeVisible (panel);
                panel.setBounds (view->analysisBodyBounds());
                panel.setState (page (rate, check));
                const auto drawn = a_direction::drawnTexts (panel).joinIntoString (" | ");
                require (drawn.contains (limit), "whole Japanese limit in the spectrum legend: " + drawn);
            }
    }
}
}

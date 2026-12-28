#pragma once

// 差を言えない帯（PRE/POST が弱い）では Δ の線を描かない。0 dB の線に読ませない（表の行 381・372）。
// 実機で出た 3 つの形（帯の外が 0、弱い帯で傾く線、無音の 0 の線）を合成の値で描いて画素で確かめる。
#include "../src/HyphaSpectrumComponent.h"
#include "../src/HyphaSpectrumGeometry.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaTheme.h"
#include "UiRefinementContract.h"

namespace hypha::tests::delta_weak_bands
{
constexpr size_t loudFirst = 100, loudLast = 160, weakBand = 40, loudBand = 130;

// kind 0: 帯 100..160 だけ音があり外は無音。kind 1: 全部の帯が弱い（床の近く）。kind 2: 無音。
inline KirinSpectrumView frame (int kind, int index)
{
    KirinSpectrumView view {};
    view.status = KIRIN_SPECTRUM_ACTIVE;
    view.has_data = view.post_has_data = 1;
    view.channel_mode = KIRIN_SPECTRUM_CHANNEL_LR;
    view.channels = 2; view.sample_rate = 48'000;
    view.presentation_end_samples = (index + 1) * 1600;
    view.aperture_samples = 4096; view.fft_size = 8192;
    view.min_hz = 10; view.max_hz = 22000; view.approximate_below_hz = 35.15625f;
    for (size_t band = 0; band < KIRIN_SPECTRUM_BAND_COUNT; ++band)
    {
        const bool loud = kind == 0 && band >= loudFirst && band <= loudLast;
        view.pre_dbfs[band] = loud ? -24.0f : kind == 1 ? -102.0f : -150.0f;
        view.post_dbfs[band] = loud ? -30.0f : kind == 1 ? -108.0f : -150.0f;
        view.display_db[band] = loud ? -6.0f : kind == 1 ? -3.0f : 0.0f;
    }
    return view;
}

inline auto editorPlot() { return ui_contract::spectrumPlotBounds (900, 600); }

inline void prepare (SpectrumComponent& view)
{
    view.setAbsoluteObservation (false); view.setSignalActive (true);
    view.setPresentationContext (presentation::forEditor (900, 600));
    view.setSize (editorPlot().width, editorPlot().height);
}

inline bool cyan (juce::Colour c) noexcept
{ return (int) c.getBlue() > (int) c.getRed() + 30 && (int) c.getGreen() > (int) c.getRed() + 20; }

// 帯の中心の列で、図の中（見出しの下）にある水色の画素の数。
inline int cyanInColumn (const juce::Image& image, const SpectrumComponent& view, size_t band)
{
    const auto plot = spectrum_geometry::dataPlotBoundsFor (view.getLocalBounds().toFloat(), false, 96.0f, false);
    const int x = juce::roundToInt (juce::jmap (spectrum_geometry::bandCentreNormalisedX (band),
                                                plot.getX(), plot.getRight()));
    int found = 0;
    for (int y = juce::roundToInt (plot.getY() + plot.getHeight() * 0.25f);
         y < juce::roundToInt (plot.getBottom() - 3.0f); ++y)
        found += cyan (image.getPixelAt (x, y));
    return found;
}

inline juce::MouseEvent click (juce::Component& component, juce::Point<float> at)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &component, &component, now, at, now, 0, false };
}

inline void verify()
{
    using ui_refinement::check;
    using ui_refinement::save;
    {
        // 灰色は 1/3 オクターブ以上の広さだけ。細い縞を並べない。
        std::array<bool, KIRIN_SPECTRUM_BAND_COUNT> weak {};
        for (size_t band = 0; band < 40; ++band) weak[band] = true;
        for (size_t band = 100; band < 103; ++band) weak[band] = true;
        for (size_t band = 150; band < weak.size(); ++band) weak[band] = band % 9 > 2;
        const auto ranges = spectrum_painter::weakRanges (weak);
        check (ranges.size() == 2 && ranges[0] == std::pair<size_t, size_t> (0, 40), "a wide weak range keeps its edges");
        check (ranges[1].first >= 145 && ranges[1].first <= 156 && ranges[1].second == weak.size(), "mostly weak bands are one range, not stripes");
        weak.fill (false);
        check (spectrum_painter::weakRanges (weak).empty(), "nothing is shaded while every band can be told");
        weak.fill (true);
        check (spectrum_painter::weakRanges (weak).size() == 1, "one range when no band can be told");
    }
    {
        SpectrumComponent view; prepare (view);
        view.setSnapshot (frame (0, 0));
        const auto image = view.createComponentSnapshot (view.getLocalBounds());
        save (image, "freq-delta-one-loud-range");
        check (cyanInColumn (image, view, loudBand) > 0, "a band with signal keeps its difference line");
        check (cyanInColumn (image, view, weakBand) == 0, "a silent band draws no difference or 0 dB line");
        check (cyanInColumn (image, view, 220) == 0, "a silent band above the signal draws no line either");
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        const auto message = i18n::tr (juce::String ("TOO QUIET TO COMPARE"));
        for (const int kind : { 1, 2 })
        {
            SpectrumComponent view; prepare (view);
            view.setSnapshot (frame (kind, 0));
            text_style::ShownTextLog ink;
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            save (image, juce::String (kind == 1 ? "freq-delta-all-weak" : "freq-delta-silent")
                             + (language == i18n::Language::english ? "-en" : "-ja"));
            for (const size_t band : { weakBand, loudBand, (size_t) 220 })
                check (cyanInColumn (image, view, band) == 0, "with every band weak there is no line at all");
            check (ink.texts().contains (message), "with every band weak one short line says why");
            check (! ink.hasOverwideLine (message), "the line fits");
        }
    }
    {
        // MARK は固定した Δ の線。弱い帯を 0 dB の線にしない。
        SpectrumComponent view; prepare (view);
        view.setSnapshot (frame (0, 0));
        const auto keyed = [&view] {
            text_style::ShownTextLog ink;
            view.createComponentSnapshot (view.getLocalBounds());
            return ink.texts().contains ("PRE") ? std::count (ink.texts().begin(), ink.texts().end(), juce::String ("MARK")) : -1;
        };
        check (keyed() == 1, "before MARK only its button carries the name");
        const auto without = view.createComponentSnapshot (view.getLocalBounds());
        const auto bounds = view.getLocalBounds().toFloat();
        const auto mark = spectrum_geometry::markBoundsFor (spectrum_geometry::plotBoundsFor (bounds),
                                                            spectrum_geometry::visualScaleFor (bounds));
        view.mouseDown (click (view, { mark.getX() + mark.getWidth() * 0.3f, mark.getCentreY() }));
        check (view.hasMark(), "mark is taken");
        check (keyed() == 2, "a held MARK is named beside the lines, also when it lies under the live one");
        const auto marked = view.createComponentSnapshot (view.getLocalBounds());
        const auto plot = spectrum_geometry::dataPlotBoundsFor (bounds, false, 96.0f, false);
        const int x = juce::roundToInt (juce::jmap (spectrum_geometry::bandCentreNormalisedX (weakBand),
                                                    plot.getX(), plot.getRight()));
        int changed = 0;
        for (int y = juce::roundToInt (plot.getY() + plot.getHeight() * 0.25f);
             y < juce::roundToInt (plot.getBottom() - 3.0f); ++y)
            changed += without.getPixelAt (x, y) != marked.getPixelAt (x, y);
        check (changed == 0, "the frozen MARK line is cut where the difference cannot be told");
    }
    // 小さい窓では釦が無い。残した MARK の名を、指していない・指して固定・固定を外した後のどれでも出す。
    // 前の幅の固定を引き継がないように、幅ごとに新しい view で最初から見る。
    for (const auto width : { 300, 375, 450 })
    {
        SpectrumComponent view; prepare (view);
        view.setSnapshot (frame (0, 0));
        const auto wide = view.getLocalBounds().toFloat();
        const auto mark = spectrum_geometry::markBoundsFor (spectrum_geometry::plotBoundsFor (wide),
                                                            spectrum_geometry::visualScaleFor (wide));
        view.mouseDown (click (view, { mark.getX() + mark.getWidth() * 0.3f, mark.getCentreY() }));
        const auto tiny = ui_contract::spectrumPlotBounds (width, width * 2 / 3);
        view.setPresentationContext (presentation::forEditor (width, width * 2 / 3));
        view.setSize (tiny.width, tiny.height);
        const auto area = view.getLocalBounds().toFloat();
        const auto names = [&view] {
            text_style::ShownTextLog ink;
            view.createComponentSnapshot (view.getLocalBounds());
            int found = 0;
            for (const auto& text : ink.texts()) found += text.contains ("MARK") ? 1 : 0;
            return found;
        };
        const int own = spectrum_geometry::markBoundsFor (spectrum_geometry::plotBoundsFor (area),
                                                          spectrum_geometry::visualScaleFor (area)).isEmpty() ? 0 : 1;
        const auto inside = spectrum_geometry::dataPlotBoundsFor (area, false, 96.0f, false).getCentre();
        check (view.hasMark() && ! view.hasFocusLock() && names() == 1 + own, "a held MARK keeps its name in a small window");
        view.mouseDown (click (view, inside));
        check (view.hasFocusLock() && names() >= 1, "and while a frequency is locked there");
        const float scale = spectrum_geometry::visualScaleFor (area);
        view.mouseDown (click (view, spectrum_geometry::focusClearBoundsFor (spectrum_geometry::readoutBoundsFor (
            spectrum_geometry::plotBoundsFor (area), scale, scale > 1.1f, true, false), scale).getCentre()));
        check (! view.hasFocusLock() && names() == 1 + own, "and after the lock is released");
        check (view.hasMark(), "reading a frequency keeps the MARK");
    }
    {
        // 固定した帯の 6 秒の履歴も、弱い帯を 0 dB の線にしない。
        SpectrumComponent view; prepare (view);
        view.setSnapshot (frame (0, 0));
        const auto bounds = view.getLocalBounds().toFloat();
        const auto plot = spectrum_geometry::dataPlotBoundsFor (bounds, false, 96.0f, false);
        view.mouseDown (click (view, { juce::jmap (spectrum_geometry::bandCentreNormalisedX (weakBand),
                                                   plot.getX(), plot.getRight()), plot.getCentreY() }));
        check (view.hasFocusLock(), "a band is locked");
        for (int index = 1; index < 90; ++index) view.setSnapshot (frame (0, index));
        const auto image = view.createComponentSnapshot (view.getLocalBounds());
        const auto trail = spectrum_geometry::focusTrailBoundsFor (bounds).reduced (8.0f, 4.0f).toNearestInt();
        int bright = 0;
        for (int y = trail.getY() + trail.getHeight() / 3; y < trail.getBottom(); ++y)
            for (int px = trail.getX() + trail.getWidth() / 2; px < trail.getRight(); ++px)
                bright += cyan (image.getPixelAt (px, y)) && image.getPixelAt (px, y).getBlue() > 140;
        check (bright == 0, "the locked band history draws no line while the difference cannot be told");
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        // 線を切った帯は、指で読む数字も「—」。吹き出しは線と同じ理由を言う。
        SpectrumComponent view; prepare (view);
        view.setSnapshot (frame (1, 0));
        const auto bounds = view.getLocalBounds().toFloat();
        const auto plot = spectrum_geometry::dataPlotBoundsFor (bounds, false, 96.0f, false);
        const auto hover = click (view, { juce::jmap (spectrum_geometry::bandCentreNormalisedX (weakBand),
                                                      plot.getX(), plot.getRight()), plot.getCentreY() });
        view.mouseMove (hover);
        text_style::ShownTextLog ink;
        view.createComponentSnapshot (view.getLocalBounds());
        const auto drawn = ink.texts().joinIntoString ("|");
        check (drawn.contains (juce::String::fromUTF8 (u8"Δ—")), "a cut band reads as no number");
        check (! drawn.contains (juce::String::fromUTF8 (u8"Δ−3.0")) && ! drawn.contains (juce::String::fromUTF8 (u8"Δ-3.0")),
               "a cut band does not read the damped difference");
        check (view.getTooltip().contains (i18n::tr ("The line is cut here: too quiet to compare, not zero difference.")),
               "the band tip says why the line is cut");
    }
    for (const int kind : { 1, 2 })
    {
        // 差を言えない時の MARK は、空の線を残さず取れなかった事を言う。
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        SpectrumComponent view; prepare (view);
        view.setSnapshot (frame (kind, 0));
        const auto bounds = view.getLocalBounds().toFloat();
        const auto mark = spectrum_geometry::markBoundsFor (spectrum_geometry::plotBoundsFor (bounds),
                                                            spectrum_geometry::visualScaleFor (bounds));
        view.mouseDown (click (view, { mark.getX() + mark.getWidth() * 0.3f, mark.getCentreY() }));
        check (! view.hasMark(), "no mark is kept when nothing can be told");
        text_style::ShownTextLog ink;
        view.createComponentSnapshot (view.getLocalBounds());
        check (ink.texts().contains (i18n::tr (juce::String ("Play, then MARK"))), "it says the mark was not taken");
    }
    std::cout << "Delta weak bands: PASS\n";
}
}

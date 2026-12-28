#pragma once

#include "CompactReviewShowcase.h"
#include "GlanceCapture.h"
#include <cstdlib>
#include <string>

// 2026-12-25: LEVEL と FREQ の前後の絵。値は GlanceCapture.h が製品の計算から書いた file だけを使う。
// 状態は 鳴っている(play)・止まった(stop)・PRE 無し(nopre)・無音(silent)、英語と日本語、300% と 100%。
namespace hypha::tests
{
// Δ の 1 枚: PRE と POST の engine が同じ位置で返した絶対値を並べる（ここの計算は引き算だけ）。
inline KirinSpectrumView glancePair (const KirinSpectrumView& post, const std::vector<KirinSpectrumView>& sources)
{
    const KirinSpectrumView* nearest = &sources.front();
    for (const auto& source : sources)
        if (std::llabs (source.presentation_end_samples - post.presentation_end_samples)
            < std::llabs (nearest->presentation_end_samples - post.presentation_end_samples))
            nearest = &source;
    auto view = freq_showcase::frame (0);
    view.sample_rate = post.sample_rate;
    view.presentation_end_samples = post.presentation_end_samples;
    view.aperture_samples = post.aperture_samples;
    view.fft_size = post.fft_size;
    view.min_hz = post.min_hz; view.max_hz = post.max_hz;
    view.approximate_below_hz = post.approximate_below_hz;
    for (size_t band = 0; band < KIRIN_SPECTRUM_BAND_COUNT; ++band)
    {
        view.pre_dbfs[band] = nearest->post_dbfs[band];
        view.post_dbfs[band] = post.post_dbfs[band];
        view.display_db[band] = post.post_dbfs[band] - nearest->post_dbfs[band];
    }
    return view;
}

inline bool writeGlancePictures (const char* capturePath, const juce::File& directory)
{
    using namespace compact_review;
    GlanceCaptured captured;
    {
        std::ifstream in (capturePath, std::ios::binary);
        glanceLoad (in, captured.playing); glanceLoad (in, captured.stopped); glanceLoad (in, captured.silent); glanceLoad (in, captured.hot);
        if (! in || ! directory.createDirectory()) { std::cerr << "glance: capture or folder missing\n"; return false; }
    }
    material_cache::Lifetime editorMaterial;
    bool written = true;
    // 「clip7」だけは作った値（CLIP の回数を 7 桁と 5 桁に書き換え、枠に入るかを見る）。
    auto many = captured.hot;
    many.frame.meter.clip_events[0] = 9'999'999u;
    many.frame.meter.clip_events[1] = 38'351u;
    const std::array<std::pair<const char*, const GlanceState*>, 6> states { { { "play", &captured.playing },
        { "stop", &captured.stopped }, { "nopre", &captured.playing }, { "silent", &captured.silent }, { "hot", &captured.hot }, { "clip7", &many } } };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        const juce::String lang (language == i18n::Language::japanese ? "ja" : "en");
        for (const int width : { 900, 600, 450, 300 })
            for (const auto& entry : states)
            {
                const auto& stateName = entry.first; // a structured binding cannot be captured in C++17
                const auto& state = entry.second;
                const bool unpaired = std::string (stateName) == "nopre";
                const bool stopped = std::string (stateName) == "stop";
                const std::unique_ptr<observatory::View> shellHeap (new observatory::View (observatory::Role::post));
                auto& shell = *shellHeap;
                shell.setVisible (true);
                shell.setSize (width, width * 2 / 3);
                shell.setObservatoryFrame (state->frame, true);
                if (state->watched) shell.setWatchDisplay (state->watch, true);
                shell.setHistory (state->history);
                shell.setConnection (juce::String::fromUTF8 (unpaired ? u8"PAIR —" : u8"PAIR 1976dd94"),
                                     unpaired ? COL_MUTED : COL_LED_BLUE,
                                     unpaired ? observatory::ConnectionState::unpaired
                                              : observatory::ConnectionState::paired);
                const auto write = [&] (const char* page, const juce::Image& image) {
                    written = written && freq_showcase::writePng (directory.getChildFile (juce::String (page) + "-"
                        + lang + "-" + juce::String (width / 3) + "-" + stateName + ".png"), image);
                };
                shell.setDomain (observatory::Domain::level);
                write ("level", renderShell (shell));
                shell.levelSplit.setPosition (level_split::standardPosition);
                write ("levelT", renderShell (shell)); // 数字の並ぶ形（NOW・LAST の札はこの形に出る）。
                shell.levelSplit.setPosition (level_split::defaultPosition);
                shell.setDomain (observatory::Domain::space);
                write ("space", renderShell (shell));
                shell.setDomain (observatory::Domain::frequency);
                for (const bool delta : { false, true })
                {
                    SpectrumComponent spectrum;
                    spectrum.setAbsoluteObservation (! delta);
                    spectrum.setSignalActive (true);
                    // 無音は PRE も POST も同じ無音なので、同じ列を両方に使う。
                    const auto& sources = std::string (stateName) == "silent" ? state->post : state->pre;
                    for (const auto& post : state->post)
                        spectrum.setSnapshot (delta && ! unpaired && ! sources.empty()
                                                  ? glancePair (post, sources) : post);
                    if (stopped) spectrum.setSignalActive (false);
                    shell.setTarget (delta ? observatory::ObservationTarget::delta : observatory::ObservationTarget::absolute);
                    write (delta ? "freqD" : "freq", compose (shell, spectrum, analysis_navigation::Page::spectrum));
                    if (width >= 450) // カーソルの読みの札（図の中ほどを指す）。
                    {
                        const auto at = spectrum.getLocalBounds().toFloat().getRelativePoint (0.55f, 0.75f);
                        const auto now = juce::Time::getCurrentTime();
                        spectrum.mouseMove ({ juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f,
                                              0.0f, 0.0f, 0.0f, &spectrum, &spectrum, now, at, now, 0, false });
                        write (delta ? "freqDH" : "freqH", compose (shell, spectrum, analysis_navigation::Page::spectrum));
                    }
                }
                shell.setTarget (observatory::ObservationTarget::absolute);
            }
    }
    return written;
}
}

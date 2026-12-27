#pragma once

// MEASURE の SOUND：止めた後の見出しを、300%（900×600）で右を切らずに出す（表の行 382）。
#include "../src/HyphaMeasurePainter.h"
#include "../src/HyphaTextStyle.h"
#include "../src/measure/SoundHero.h"
#include "UiRefinementContract.h"

namespace hypha::tests::sound_headline
{
inline void verify()
{
    using ui_refinement::check;
    KirinMeasureSoundView view {};
    for (int i = 0; i < 57; ++i) // 6 秒。最後は止まる 0.3 秒前。
        view.points[view.count++] = { 5.9 - 0.1 * i, -23.0, -29.0, -6.0 };
    const auto context = presentation::forEditor (900, 600);
    const juce::String status ("Measurement complete at 08:57:53. Play to measure again");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        juce::Image image (juce::Image::ARGB, 854, 400, true); // 900×600 の SOUND の面（実機の写真の幅）
        juce::Graphics g (image);
        text_style::ShownTextLog ink;
        check (measure_face::paintSoundHero (g, image.getBounds(), context, view, status, {}), "SOUND is drawn");
        ui_refinement::save (image, language == i18n::Language::english ? "sound-finished-en" : "sound-finished-ja");
        // 差は文ではなく大きい数字 1 か所で出す（B-13228）。その数字が欠けずに出る事を見る。
        const auto difference = juce::String::fromUTF8 (u8"−") + measure_face::sound_hero::amount (-6.0) + " LU";
        check (ink.texts().contains (difference), "the finished difference is drawn whole");
        check (! ink.hasOverwideLine (difference), "the finished difference is not cut at 300%");
        const auto note = i18n::tr (status);
        check (ink.texts().joinIntoString ({}).contains (note), "the completion note stays");
        check (! ink.hasOverwideLine (note), "the completion note is not cut");
    }
    std::cout << "Sound headline: PASS\n";
}
}

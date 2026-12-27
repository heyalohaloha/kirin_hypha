#pragma once

#include "../src/HyphaIvoryAltFace.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaLuFacePainter.h"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace hypha::tests::ivory_vu_contract
{
template<class Area, class Require>
void compareMeasuredSongPaint (Area box, const juce::String& song, const juce::Font& chosen, Require require)
{
    juce::Image oldPath (juce::Image::ARGB, 240, 45, true);
    juce::Image candidate (juce::Image::ARGB, 240, 45, true);
    {
        juce::Graphics g (oldPath);
        g.setColour (juce::Colours::white);
        g.setFont (minimumLabelFont (chosen, chosen.getHeight()));
        g.drawText (song, box, juce::Justification::centredLeft, false);
    }
    text_style::ShownTextLog log;
    {
        juce::Graphics g (candidate);
        g.setColour (juce::Colours::white);
        text_style::drawMeasured (g, song, box, chosen, juce::Justification::centredLeft);
        require (g.getCurrentFont() == chosen, "the chosen face, style and height remain selected");
    }
    require (log.texts().size() == 1 && log.texts()[0] == song && log.areas()[0] == box.toFloat(),
             "the exact prepared song and box are recorded without a second translation");
    int ink = 0;
    for (int y = 0; y < candidate.getHeight(); ++y)
        for (int x = 0; x < candidate.getWidth(); ++x)
        {
            const auto after = candidate.getPixelAt (x, y);
            require (oldPath.getPixelAt (x, y) == after, "measured song ink matches the direct draw");
            ink += after.getAlpha() != 0;
        }
    require (ink > 0, "parity must include actual song ink");
}

template<class Require>
void verifyIvoryNotices900 (Require require)
{
    namespace vu = hybrid_vu;
    using Role = observatory::Role;
    using Zero = lu_needle::Zero;
    struct Scene { Role role; Zero zero; const char* key; };
    const Scene scenes[] {
        { Role::pre, Zero::noSong, "CHOOSE A SONG IN POST REFERENCE" },
        { Role::post, Zero::noSong, "CHOOSE A SONG IN B OR C" },
        { Role::pre, Zero::noValue, "NOT MEASURED IN KIRIN OS" },
        { Role::post, Zero::noValue, "NOT MEASURED IN KIRIN OS" },
    };
    for (auto lang : { i18n::Language::japanese, i18n::Language::english })
        for (const auto& scene : scenes)
        {
            const i18n::ScopedLanguage language (lang);
            KirinMeterSession meter {};
            KirinWatchDisplay watch {};
            vu::State state { scene.role, meter, watch, true, true };
            state.presentation = presentation::forEditor (900, 600);
            state.material = meter_material::Material::ivory;
            lu_needle::Facts facts;
            facts.readable = true;
            facts.zero = scene.zero;
            const vu::lu_face::Frame frame { state, facts };
            std::vector<vu::lu_face::TextBox> drawn;
            juce::Image image (juce::Image::ARGB, 900, 600, true);
            juce::Graphics graphics (image);
            text_style::ShownTextLog evidence;
            vu::lu_face::paintLive (graphics, { 0, 0, 900, 600 }, frame, &drawn);
            const auto expected = i18n::tr (scene.key);
            auto item = std::find_if (drawn.begin(), drawn.end(), [&] (const auto& box) { return box.text == expected; });
            // The PRE notice may take two rows at the same size (never cut): check each row's own box.
            juce::String checked = expected;
            if (item == drawn.end())
                for (auto first = drawn.begin(); first != drawn.end() && first + 1 != drawn.end(); ++first)
                    if (first->text + " " + (first + 1)->text == expected)
                    {
                        item = first + 1; // the longer row
                        checked = item->text;
                        break;
                    }
            if (item == drawn.end()) // say which notice and what was drawn instead
            {
                std::cerr << "ivory notice missing: " << scene.key << " expected " << expected.toRawUTF8() << " drawn";
                for (const auto& box : drawn) std::cerr << " [" << box.text.toRawUTF8() << ']';
                std::cerr << '\n';
            }
            require (item != drawn.end(), "900x600 ivory notice is present in full");
            if (item == drawn.end()) continue;
            const auto room = item->area.getWidth() - 2.0f;
            auto context = state.presentation;
            context.referenceCompact = true;
            const auto base = labelFont (context, typography::TextRole::legend, typography::Composition::instrument);
            const auto actual = vu::ivory_alt::noticeFont (base, checked);
           #if JUCE_MAC
            if (lang == i18n::Language::japanese && juce::Font::findAllTypefaceStyles ("Hiragino Sans").contains ("W3"))
                require (actual.getTypefaceName() == "Hiragino Sans" && actual.getTypefaceStyle() == "W3"
                         && std::abs (actual.getExtraKerningFactor() + 0.03f) < 0.0001f,
                         "900x600 Japanese uses the real W3 font when available");
           #endif
            const auto width = actual.getStringWidthFloat (checked);
            const auto spare = room - width;
            require (item->fontHeight == actual.getHeight() && ! evidence.hasOverwideLine (checked),
                     "the actual font height and draw measurement agree");
            std::cout << "ivory_notice_900\t" << (lang == i18n::Language::japanese ? "JA" : "EN") << '\t'
                      << (scene.role == Role::pre ? "PRE" : "POST") << '\t' << expected << '\t'
                      << room << '\t' << width << '\t' << spare << '\n';
            require (width > 0.0f && spare >= 0.0f, "same-font text fits the actual box");
        }
}

template<class Require>
void verifyMeasuredSongPaint (Require require)
{
    verifyIvoryNotices900 (require);
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    const auto base = labelFont (presentation::forEditor (450, 300), typography::TextRole::legend,
                                 typography::Composition::instrument);
    const auto ascii = juce::String ("PREPARING"); // A synthetic title that would otherwise translate.
    const auto song = juce::String::fromUTF8 (u8"テスト曲 · v3");
    const auto latin = hybrid_vu::ivory_alt::songNameFont (base, ascii);
    const auto native = hybrid_vu::ivory_alt::songNameFont (base, song);
    require (latin == base && native.getHeight() == base.getHeight(), "song selection preserves the ASCII face and chosen height");
    compareMeasuredSongPaint (juce::Rectangle<int> (5, 7, 205, 30), song, native, require);
    compareMeasuredSongPaint (juce::Rectangle<float> (5.4f, 7.6f, 205.0f, 30.0f), song, native, require);
    compareMeasuredSongPaint (juce::Rectangle<float> (5.4f, 7.6f, 205.0f, 30.0f), ascii, latin, require);
}
}

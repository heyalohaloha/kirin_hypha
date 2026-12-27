#pragma once
#include "../src/HyphaIvoryVu.h"
#include "../src/HyphaIvoryVuUnit.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaVuLayerCache.h"
#include "../src/HyphaTruePeakRail.h"
#include <array>
#include <cmath>
#include <limits>
#include <iostream>

namespace hypha::tests::ivory_vu_s1
{
namespace vu = hybrid_vu;
namespace face = hybrid_vu::ivory;

inline double luminance (juce::Colour c)
{
    const auto lin = [] (double x) { return x <= 0.04045 ? x / 12.92 : std::pow ((x + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin (c.getFloatRed()) + 0.7152 * lin (c.getFloatGreen()) + 0.0722 * lin (c.getFloatBlue());
}
inline double contrast (juce::Colour a, juce::Colour b)
{
    const auto x = luminance (a), y = luminance (b);
    return (std::max (x, y) + 0.05) / (std::min (x, y) + 0.05);
}
template <typename Require>
void verify (const vu::State& source, Require&& require)
{
    auto state = source;
    state.material = meter_material::Material::ivory;
    for (const auto calibration : { -12, -14, -18, -20 })
    {
        for (const auto& pair : std::array<std::pair<int, float>, 6> {{
                 { -20, -44.0f }, { -10, -29.503f }, { -5, -13.002f },
                 { -3, -3.240f }, { 0, 16.341f }, { 3, 44.0f } }})
        {
            const auto angle = face::angleDegrees (vu::needleNormalized (calibration + pair.first, calibration, state.material));
            require (std::abs (angle - pair.second) <= 0.5f, "ivory needle angles follow physical VU and current calibration");
        }
        require (vu::needleNormalized (-200.0, calibration, state.material) == 0.0f
                     && vu::needleNormalized (std::numeric_limits<double>::quiet_NaN(), calibration, state.material) == 0.0f
                     && vu::needleNormalized (20.0, calibration, state.material) == 1.0f,
                 "ivory has the same silent/out-of-range limits as its scale endpoints");
    }
    const auto draw = [&] (juce::Rectangle<int> box, float scale, bool cached, vu::LayerCache& cache, float next = -1.0f)
    {
        juce::Image image (juce::Image::ARGB, juce::roundToInt (box.getWidth() * scale),
                           juce::roundToInt (box.getHeight() * scale), true);
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (scale));
        const auto norm = [&] (int c) {
            return next >= 0.0f ? next : vu::needleNormalized (state.meter.channel_vu_dbfs[c], state.calibrationDbfs, state.material);
        };
        if (cached) cache.paint (g, box, state, scale, norm (0), norm (1));
        else vu::paint (g, box, state);
        return image;
    };
    bool parityAgrees = true;
    for (const auto& sample : std::array<std::pair<juce::Rectangle<int>, float>, 2> {{
             { { 0, 0, 900, 600 }, 1.0f }, { { 0, 0, 300, 200 }, 2.0f } }})
    {
        const auto& box = sample.first;
        const auto scale = sample.second;
        vu::LayerCache cache;
        const auto direct = draw (box, scale, false, cache);
        const auto layered = draw (box, scale, true, cache);
        struct Region
        {
            int changed = 0, overOne = 0, maximum = 0;
            juce::Rectangle<int> box;
        };
        std::array<Region, 4> regions;
        const auto location = [&] (juce::Point<float> p)
        {
            for (int c = 0; c < 2; ++c)
            {
                const auto plate = face::plate (box, c);
                if (plate.map (face::domeBounds()).expanded (4.0f).contains (p)) return 0u;
                if (plate.area.expanded (2.0f).contains (p)) return 1u;
            }
            return face::peakRow (box).expanded (1.0f).contains (p) ? 2u : 3u;
        };
        int differences = 0, overOne = 0, largest = 0;
        for (int y = 0; y < direct.getHeight(); ++y)
            for (int x = 0; x < direct.getWidth(); ++x)
            {
                const auto a = direct.getPixelAt (x, y), b = layered.getPixelAt (x, y);
                const auto difference = juce::jmax (std::abs (int (a.getRed()) - int (b.getRed())),
                    std::abs (int (a.getGreen()) - int (b.getGreen())), std::abs (int (a.getBlue()) - int (b.getBlue())),
                    std::abs (int (a.getAlpha()) - int (b.getAlpha())));
                differences += difference != 0; overOne += difference > 1; largest = std::max (largest, difference);
                if (difference != 0)
                {
                    auto& part = regions[location ({ (x + 0.5f) / scale, (y + 0.5f) / scale })];
                    ++part.changed;
                    part.overOne += difference > 1;
                    part.maximum = std::max (part.maximum, difference);
                    const juce::Rectangle<int> pixel (x, y, 1, 1);
                    part.box = part.changed == 1 ? pixel : part.box.getUnion (pixel);
                }
            }
        parityAgrees = (largest <= 2 && overOne <= 64
                         && differences <= direct.getWidth() * direct.getHeight() / 100) && parityAgrees;
        constexpr std::array<const char*, 4> names { "dome", "rest-of-plate", "TP-row", "other" };
        for (size_t i = 0; i < names.size(); ++i)
        {
            const auto& part = regions[i];
            std::cout << "ivory parity width=" << box.getWidth() << " scale=" << scale
                      << " zone=" << names[i] << " changed=" << part.changed
                      << " over1=" << part.overOne << " max=" << part.maximum
                      << " bbox=" << part.box.toString() << std::endl;
        }
        const auto before = draw (box, scale, true, cache, 0.0f);
        const auto after = draw (box, scale, true, cache, 1.0f);
        require (cache.staticBuildsForTest() == 1, "a needle-only frame never rebuilds the ivory plate");
        auto dirty = vu::needleDirtyRegions (box, 0, 0.0f, 1.0f, state.material);
        dirty.add (vu::needleDirtyRegions (box, 1, 0.0f, 1.0f, state.material));
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto dome = face::plate (box, channel).map (face::domeBounds()).getSmallestIntegerContainer();
            require (dirty.containsPoint (dome.getX(), dome.getY())
                         && dirty.containsPoint (dome.getRight() - 1, dome.getBottom() - 1),
                     "ivory dirty rectangles include the whole dome");
        }
        for (int y = 0; y < before.getHeight(); ++y)
            for (int x = 0; x < before.getWidth(); ++x)
                if (before.getPixelAt (x, y) != after.getPixelAt (x, y))
                    require (dirty.containsPoint (static_cast<int> (x / scale), static_cast<int> (y / scale)),
                             "ivory repaint covers the two needle shadows and changed needle pixels");
    }
    for (const auto& size : std::array<juce::Point<int>, 6> {{
             { 300, 200 }, { 375, 250 }, { 450, 300 }, { 600, 400 }, { 900, 600 }, { 1350, 900 } }})
    {
        const juce::Rectangle<int> bounds (0, 0, size.x, size.y);
        state.presentation = presentation::forEditor (size.x, size.y);
        const auto left = face::plate (bounds, 0), right = face::plate (bounds, 1);
        require (left.area.getHeight() >= 80.0f && !left.area.intersects (right.area)
                     && std::abs (left.area.getWidth() / left.area.getHeight() - 300.0f / 190.0f) < 0.001f,
                 "ivory plates stay separate and keep their proportions above the minimum height");
        juce::Image backdrop (juce::Image::ARGB, size.x, size.y, true);
        { juce::Graphics g (backdrop); face::paintPlate (g, left); face::paintPlate (g, right); }
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto plate = channel == 0 ? left : right;
            const auto names = face::labels (plate, state, channel);
            const auto shows = [&] (const juce::String& text) {
                return std::any_of (names.begin(), names.end(), [&] (const auto& label) { return label.text == text; });
            };
            require (shows ("VU"), "VU remains visible without shrinking at every size");
            require (shows (channel == 0 ? "L" : "R"), "channel remains visible without shrinking at every size");
            if (size.x >= 450)
                require (shows ("0 VU=" + face::number (state.calibrationDbfs)), "larger ivory plates show the exact calibration");
            if (plate.area.getWidth() < 200.0f)
                require (!shows (face::number (-20)) && !shows ("+3") && shows (face::number (-10)) && shows (face::number (-5)) && shows ("0"),
                         "compact ivory shows the requested middle numbers, never end numbers on the window edge");
            require (shows ("VOLUME UNITS") == (plate.area.getWidth() >= 300.0f),
                     "only the large ivory plate has the secondary units caption");
            const auto numericFace = labelFont (state.presentation, typography::TextRole::axis,
                                                typography::Composition::instrument).withStyle (juce::Font::bold);
            for (const auto& label : names)
                if (label.text.startsWithChar ('-') || label.text.startsWithChar ('+')
                    || label.text.startsWith ("0 VU=") || label.text == "0")
                    require (label.font.getTypefaceName() == numericFace.getTypefaceName()
                                 && label.font.getTypefaceStyle() == numericFace.getTypefaceStyle(),
                             "signed VU figures and calibration stay in the same Latin typeface and weight");
            for (size_t index = 0; index < names.size(); ++index)
            {
                const auto& label = names[index];
                require (label.font.getHeight() >= 12.0f && plate.map (face::window).contains (label.area),
                         "ivory text is legible and in the paper window");
                for (size_t j = index + 1; j < names.size(); ++j)
                    require (!label.area.intersects (names[j].area), "ivory labels never overlap");
                const auto center = label.area.getCentre();
                const auto paper = backdrop.getPixelAt (juce::roundToInt (center.x), juce::roundToInt (center.y));
                require (contrast (label.colour, paper) >= 4.5, "ivory ink contrast is measured against its painted position");
            }
        }
    }
    // Test the exact B geometry and displayed TP pixels in both languages, on all supported sizes.
    for (const auto preset : observatory::sizePresets)
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (lang);
        const juce::Rectangle<int> bounds (0, 0, preset.width, preset.height);
        state.presentation = presentation::forEditor (preset.width, preset.height);
        const auto faceBounds = face::railFace (bounds);
        const auto row = face::peakRow (bounds);
        require (faceBounds.contains (row) && face::plate (bounds, 0).area.getBottom() < row.getY()
                     && face::plate (bounds, 1).area.getBottom() < row.getY(),
                 "the B rail occupies the bottom strip only and never overlaps either plate");
        auto meter = state.meter;
        meter.channels = 2;
        const vu::State railState { state.role, meter, state.watch, true, true, state.watchAvailable,
            state.shortTermLoudness, state.recording, state.connectionText, state.connectionColour,
            state.jungle, state.presentation, state.calibrationDbfs, true, state.material };
        const auto render = [&] (bool fieldOnly = false)
        {
            juce::Image image (juce::Image::ARGB, preset.width * 2, preset.height * 2, true);
            juce::Graphics g (image); g.addTransform (juce::AffineTransform::scale (2.0f));
            if (fieldOnly) vu::paintVuStatic (g, bounds, railState);
            else vu::paint (g, bounds, railState);
            return image;
        };
        const auto quiet = std::numeric_limits<double>::quiet_NaN();
        for (int channel = 0; channel < 2; ++channel)
        {
            meter.channel_instant_true_peak_dbtp[channel] = quiet;
            meter.channel_max_true_peak_dbtp[channel] = quiet;
            meter.channel_clip_latched[channel] = 0;
        }
        const auto field = render (true);
        const auto sample = [] (const juce::Image& image, juce::Point<float> point) {
            return image.getPixelAt (juce::roundToInt (point.x * 2), juce::roundToInt (point.y * 2));
        };
        const auto interior = faceBounds.reduced (2.0f);
        for (const auto p : { interior.getTopLeft(), interior.getTopRight(), interior.getBottomLeft(),
                             interior.getBottomRight(), interior.getCentre() })
            require (luminance (sample (field, p)) < 0.14, "old copper and glass are absent from the ivory field");
        const auto silent = render();
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto half = face::peakHalf (bounds, channel);
            const auto pFor = [&] (double value) { return face::peakPoint (bounds, channel, vu::truePeakNormalized (value)); };
            const auto lamp = face::clipPoint (bounds, channel);
            require (pFor (-28).x < pFor (-24).x && pFor (-24).x < pFor (-6).x
                         && pFor (-6).x < pFor (0).x && pFor (0).x < pFor (3).x
                         && pFor (3).x < lamp.x && pFor (-28).y == pFor (3).y && half.contains (lamp),
                     "both TP rails rise to the right and finish before their CLIP lamp");
            const auto font = face::peakLabelFont (state.presentation);
            const auto words = face::peakLabels (bounds, channel, state.presentation);
            const auto name = face::peakNameArea (bounds, channel);
            require (font.getHeight() >= 12.0f && half.contains (name)
                         && contrast (COL_NORMAL, sample (field, name.getCentre())) >= 4.5,
                     "TP channel label fits its own row at min 12px and remains legible");
            const auto has = [&] (const char* text) {
                return std::any_of (words.begin(), words.end(), [&] (const auto& word) { return word.text == text; });
            };
            require ((preset.width == 300 && words.empty())
                         || (preset.width == 375 && has ("0") && !has ("+3"))
                         || (preset.width > 375 && !words.empty() && words.front().text == "+3"),
                     "100 percent hides figures; 125 retains zero; larger widths keep +3");
            require (contrast (juce::Colour (face::clipRim), sample (silent, lamp)) >= 3.0,
                     "the inactive CLIP rim contrasts against its visible well at least 3:1");
            const auto rimY = lamp.y - juce::jmax (7.0f * face::layoutScale (bounds), 3.0f);
            double rimContrast = 0.0;
            for (const auto offset : { 0.25f, 0.5f, 0.75f })
                rimContrast = std::max (rimContrast,
                    contrast (sample (silent, { lamp.x, rimY + offset }), sample (silent, lamp)));
            require (rimContrast >= 3.0, "inactive CLIP rim is actually visible at Retina scale");
            for (size_t i = 0; i < words.size(); ++i)
            {
                const auto& word = words[i];
                require (half.contains (word.area), "TP numbers stay in their half");
                for (size_t j = i + 1; j < words.size(); ++j)
                    require (!word.area.intersects (words[j].area), "TP numbers never overlap");
                if (preset.width >= 600)
                    require (!word.area.intersects (face::clipNameArea (bounds, channel)), "TP numbers never overlap CLIP");
                // Compare antialiased pixels to the exact visible SOLID ink at Retina scale.
                juce::Image expected (juce::Image::ARGB, preset.width * 2, preset.height * 2, true);
                { juce::Graphics g (expected); g.addTransform (juce::AffineTransform::scale (2.0f));
                  g.setColour (COL_NORMAL); drawTabularText (g, font, word.text, word.area, juce::Justification::centred); }
                int opaque = 0;
                const auto glyph = (word.area * 2.0f).getSmallestIntegerContainer();
                for (int y = glyph.getY(); y < glyph.getBottom(); ++y)
                    for (int x = glyph.getX(); x < glyph.getRight(); ++x)
                        if (expected.getPixelAt (x, y).getAlpha() == 255)
                        {
                            ++opaque;
                            require (silent.getPixelAt (x, y).getARGB() == expected.getPixelAt (x, y).getARGB(),
                                     "retina TP glyph ink is visible above the B rail");
                        }
                require (opaque > 0, "a TP number has solid Retina pixels to verify");
            }
            const auto unit = face::peakUnitArea (bounds, channel, state.presentation);
            require (preset.width < 900 || ! unit.isEmpty(), "300 percent names the TP scale unit");
            require (unit.isEmpty() || half.contains (unit), "TP unit stays in its half");
            for (const auto& word : words)
                require (unit.isEmpty() || ! unit.intersects (word.area), "TP unit never overlaps a number");
            meter.channel_max_true_peak_dbtp[channel] = -6.0;
        }
        const auto heldOnly = render();
        for (int channel = 0; channel < 2; ++channel)
        {
            meter.channel_instant_true_peak_dbtp[channel] = 3.1;
            meter.channel_clip_latched[channel] = 1;
        }
        const auto over = render();
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto lamp = face::clipPoint (bounds, channel);
            const auto light = sample (over, lamp);
            require (luminance (light) > luminance (sample (silent, lamp))
                         && light.getRed() > light.getBlue(), "both latched lamps show the existing warm clip tint at the far right");
            const auto railEnd = face::peakPoint (bounds, channel, 1.0f);
            require (sample (silent, railEnd) != sample (over, railEnd), "positive TP overshoot lights the right-hand rail end");
            const auto hold = face::peakPoint (bounds, channel, vu::truePeakNormalized (-6.0));
            require (sample (heldOnly, hold) != sample (silent, hold),
                     "held TP alone paints at the exact level position without any current TP");
        }
        // H808: mono hides the right TP name, so compare against a mono rendering without old values.
        meter.channels = 1;
        const auto monoImage = render();
        const auto withOld = meter;
        for (int channel = 0; channel < 2; ++channel)
        {
            meter.channel_max_true_peak_dbtp[channel] = meter.channel_instant_true_peak_dbtp[channel] = std::numeric_limits<double>::quiet_NaN();
            meter.channel_clip_latched[channel] = 0;
        }
        const auto monoSilent = render();
        meter = withOld;
        const auto rightPixels = (face::peakHalf (bounds, 1).reduced (1.0f) * 2.0f).getSmallestIntegerContainer();
        int rightDifferences = 0;
        for (int y = rightPixels.getY(); y < rightPixels.getBottom(); ++y)
            for (int x = rightPixels.getX(); x < rightPixels.getRight(); ++x)
                rightDifferences += monoImage.getPixelAt (x, y) != monoSilent.getPixelAt (x, y);
        require (rightDifferences == 0, "mono R stays wholly off even with old R peak and clip values");
    }
    KirinMeterSession mono = state.meter;
    mono.channels = 1;
    const vu::State monoState { state.role, mono, state.watch, state.currentAvailable, state.cumulativeAvailable,
        state.watchAvailable, state.shortTermLoudness, state.recording, state.connectionText,
        state.connectionColour, state.jungle, presentation::forEditor (300, 200), state.calibrationDbfs, true, state.material };
    const auto right = face::labels (face::plate ({ 0, 0, 300, 200 }, 1), monoState, 1);
    require (std::any_of (right.begin(), right.end(), [] (const auto& label) { return label.text == hypha::emDash(); }),
             "ivory mono clearly marks the absent R channel");
    require (parityAgrees, "ivory static/dynamic layering agrees with direct rendering within the existing alpha tolerance");
}

template <typename Require>
void writePreviews (const vu::State& state, Require&& require)
{
    const auto preview = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
    if (preview.isEmpty()) return;
    auto meter = state.meter;
    vu::State renderState { observatory::Role::post, meter, state.watch, state.currentAvailable, state.cumulativeAvailable,
        state.watchAvailable, false, false, {}, state.connectionColour, false, state.presentation, -18, true, meter_material::Material::ivory };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    for (const auto size : observatory::sizePresets)
    for (const auto level : { -18, -10, 0, 3 })
    {
        const i18n::ScopedLanguage scoped (lang);
        renderState.presentation = presentation::forEditor (size.width, size.height);
        meter.channel_vu_dbfs[0] = meter.channel_vu_dbfs[1] = renderState.calibrationDbfs + level;
        juce::Image image (juce::Image::ARGB, size.width, size.height, true);
        juce::Graphics g (image); vu::paint (g, image.getBounds(), renderState);
        const auto suffix = lang == i18n::Language::japanese ? "-ja.png" : "-en.png";
        const auto file = juce::File (preview).getChildFile ("post-hybrid-vu-ivory-vu"
            + juce::String (level) + "-w" + juce::String (size.width) + suffix);
        auto output = file.createOutputStream();
        require (output && output->setPosition (0) && output->truncate().wasOk()
                    && juce::PNGImageFormat().writeImageToStream (image, *output),
                 "ivory synthetic preview writes only under the requested existing preview root");
    }
}
}

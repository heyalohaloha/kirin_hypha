#pragma once
#include "../src/HyphaIvoryAltFace.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaLuFacePainter.h"
#include "../src/HyphaMetricInstrumentCandidate.h"

namespace hypha::tests::ivory_vu_s2
{
namespace vu = hybrid_vu;

inline juce::Image paintSample (const vu::State& state, juce::Rectangle<int> bounds,
                                metric_needle::Face face, bool valid,
                                std::vector<vu::lu_face::TextBox>* trace = nullptr)
{
    juce::Image image (juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true);
    juce::Graphics g (image);
    const auto pre = state.role == observatory::Role::pre;
    if (face == metric_needle::Face::lu)
    {
        lu_needle::Facts facts;
        facts.readable = true;
        facts.zero = lu_needle::Zero::ready;
        facts.song = i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"テスト曲") : juce::String ("Synthetic song");
        facts.zeroLufs = -18.0;
        facts.band = { -22.0, -15.0 };
        facts.samePlace = pre ? lu_needle::SamePlace::off : lu_needle::SamePlace::shown;
        facts.samePlaceLufs = -18.8;
        const auto window = lu_needle::Window::momentary;
        auto data = lu_needle::reading (facts, window, valid ? -15.0 : lu_needle::nan, pre ? lu_needle::nan : 3.5);
        vu::lu_face::Frame view { state, facts, window, data, lu_needle::normalized (data.own),
            lu_needle::normalized (data.pre), lu_needle::normalized (data.samePlace), -2.0, lu_needle::normalized (-2.0) };
        vu::lu_face::paint (g, bounds, view, trace);
    }
    else
    {
        metric_needle::Frame frame;
        frame.face = face;
        frame.status = metric_needle::Status::ready;
        frame.ownIsPre = pre;
        frame.own = valid ? 18.0 : metric_needle::missing;
        frame.pre = pre ? metric_needle::missing : 12.0;
        frame.reference = pre ? metric_needle::missing : 14.0;
        frame.median = 13.0;
        frame.band = { 9.0, 16.0 };
        frame.song = i18n::current() == i18n::Language::japanese ? u8"テスト曲" : "Synthetic song";
        metric_needle::FrameUpdate admission;
        admission.replace (frame);
        metric_face::paintIvoryMetric (g, bounds, state, admission.current());
    }
    return image;
}

template <typename Require>
void verify (const vu::State& original, Require&& require)
{
    const auto luma = [] (juce::Colour colour) {
        const auto linear = [] (double c) { return c <= 0.04045 ? c / 12.92 : std::pow ((c + 0.055) / 1.055, 2.4); };
        return 0.2126 * linear (colour.getFloatRed()) + 0.7152 * linear (colour.getFloatGreen())
             + 0.0722 * linear (colour.getFloatBlue());
    };
    const auto contrast = [&] (juce::Colour first, juce::Colour second) {
        const auto a = luma (first), b = luma (second);
        return (std::max (a, b) + 0.05) / (std::min (a, b) + 0.05);
    };
    require (contrast (COL_NORMAL, BG) >= 4.5, "Ivory S2 PRE footer uses high contrast text");
    for (const auto companion : { vu::ivory_alt::companionPre, vu::ivory_alt::companionRef })
        require (contrast (juce::Colour (companion), juce::Colour (vu::ivory::paper[2])) >= 3.0,
                 "Ivory S2 companion needle palette contrasts against the paper");
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (lang);
        for (const auto preset : observatory::sizePresets)
        {
            const auto lu = vu::ivory_alt::luDeltaLabel (preset.width <= 375 ? "M" : "S", "+3.5");
            require ((lu.startsWith ("M ") || lu.startsWith ("S ")) && lu.contains ("POST - PRE")
                         && lu.endsWith (" LU"), "Ivory diff states window, operands and LU");
            for (const auto face : { metric_needle::Face::psr, metric_needle::Face::crest, metric_needle::Face::sharp })
            {
                const auto label = juce::String (metric_needle::label (face));
                const auto unit = juce::String (metric_needle::unit (face));
                const auto zero = vu::ivory_alt::metricZeroLabel (label, "13.00", unit);
                require (zero.startsWith (label + " 0 = ") && zero.endsWith (unit),
                         "Ivory metric reference gives measurement name, zero and unit");
            }
        }
    }
    for (const auto role : { observatory::Role::pre, observatory::Role::post })
    for (const auto preset : observatory::sizePresets)
    {
        const juce::Rectangle<int> bounds (0, 0, preset.width, preset.height);
        const auto layout = vu::ivory_alt::layout (bounds, role);
        const auto pre = role == observatory::Role::pre;
        require (layout.count == (pre ? 1 : 2), "Ivory S2 has one PRE and two POST instrument plates");
        require (layout.footer.getBottom() < vu::ivory::peakRow (bounds).getY(), "Ivory S2 footer remains above common TP/CLIP");
        for (int c = 0; c < layout.count; ++c)
        {
            const auto area = layout.plates[static_cast<size_t> (c)].area;
            require (!area.isEmpty() && area.getHeight() >= 72.0f && vu::ivory::railFace (bounds).contains (area)
                         && area.getBottom() < layout.footer.getY(), "Ivory S2 plate is separate from footer and TP");
        }
        if (!pre) require (!layout.plates[0].area.intersects (layout.plates[1].area), "Ivory S2 two dials do not overlap");
        if (pre && preset.width >= 450)
            require (!layout.sideLeft.isEmpty() && !layout.sideRight.isEmpty()
                        && !layout.sideLeft.intersects (layout.plates[0].area)
                        && !layout.sideRight.intersects (layout.plates[0].area), "PRE S2 reserves side readouts without shrinking the dial");
        if (preset.width != 600) continue;
        auto meter = original.meter;
        const vu::State state { role, meter, original.watch, true, true, original.watchAvailable,
            false, false, {}, original.connectionColour, false,
            presentation::forEditor (preset.width, preset.height), -18, true, meter_material::Material::ivory };
        if (!pre)
        {
            std::vector<vu::lu_face::TextBox> labels;
            paintSample (state, bounds, metric_needle::Face::lu, true, &labels);
            const auto findLabel = [&] (auto predicate) {
                return std::find_if (labels.begin(), labels.end(),
                                     [&] (const auto& box) { return predicate (box.text); });
            };
            const auto preLabel = findLabel ([] (const auto& label) { return label == "PRE"; });
            const auto refLabel = findLabel ([] (const auto& label) { return label == "REF"; });
            const auto song = findLabel ([] (const auto& label) { return label.startsWith ("0 = "); });
            require (preLabel != labels.end() && refLabel != labels.end() && song != labels.end()
                     && preLabel->area.getUnion (refLabel->area).contains (
                         layout.plates[0].area.getCentreX(), preLabel->area.getCentreY())
                     && preLabel->area.getY() >= layout.plates[0].area.getBottom()
                     && !preLabel->area.intersects (song->area) && !refLabel->area.intersects (song->area),
                     "Ivory LU companion labels identify the left dial without overlapping the reference song");
        }
        for (const auto face : { metric_needle::Face::lu, metric_needle::Face::psr,
                                 metric_needle::Face::crest, metric_needle::Face::sharp })
        {
            const auto shown = paintSample (state, bounds, face, true);
            const auto missing = paintSample (state, bounds, face, false);
            const auto slot = face == metric_needle::Face::lu || pre ? 0 : 1;
            const auto area = layout.plates[static_cast<size_t> (slot)].map (vu::ivory::window)
                .reduced (3.0f).getSmallestIntegerContainer().getIntersection (bounds);
            int differences = 0;
            for (int y = area.getY(); y < area.getBottom(); ++y)
                for (int x = area.getX(); x < area.getRight(); ++x)
                    differences += shown.getPixelAt (x, y) != missing.getPixelAt (x, y);
            require (differences > 20, "Ivory S2 omits the missing own needle without inventing a value");
        }
    }
    auto glass = original;
    metric_needle::Frame frame;
    juce::Image image (juce::Image::ARGB, 300, 200, true);
    juce::Graphics g (image);
    require (!metric_face::paintIvoryMetric (g, image.getBounds(), glass, frame), "Glass never enters the Ivory S2 metric painter");
}

template <typename Require>
void writePreviews (const vu::State& original, Require&& require)
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
    if (dir.isEmpty()) return;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    for (const auto preset : observatory::sizePresets)
    for (const auto role : { observatory::Role::pre, observatory::Role::post })
    for (const auto face : { metric_needle::Face::lu, metric_needle::Face::psr,
                             metric_needle::Face::crest, metric_needle::Face::sharp })
    {
        const auto pre = role == observatory::Role::pre;
        if (pre && face == metric_needle::Face::crest) continue;
        if (face == metric_needle::Face::sharp && (pre || preset.width != 900)) continue;
        const i18n::ScopedLanguage scoped (lang);
        const juce::Rectangle<int> bounds (0, 0, preset.width, preset.height);
        const vu::State state { role, original.meter, original.watch, true, true, original.watchAvailable,
            false, false, {}, original.connectionColour, false,
            presentation::forEditor (preset.width, preset.height), -18, true, meter_material::Material::ivory };
        const auto image = paintSample (state, bounds, face, true);
        const auto name = juce::String (pre ? "pre" : "post") + "-hybrid-ivory-s2-"
            + metric_needle::label (face) + "-w" + juce::String (preset.width)
            + (lang == i18n::Language::japanese ? "-ja.png" : "-en.png");
        auto out = juce::File (dir).getChildFile (name).createOutputStream();
        require (out && out->setPosition (0) && out->truncate().wasOk()
                    && juce::PNGImageFormat().writeImageToStream (image, *out),
                 "Ivory S2 synthetic preview writes only under the existing preview root");
    }
}
}

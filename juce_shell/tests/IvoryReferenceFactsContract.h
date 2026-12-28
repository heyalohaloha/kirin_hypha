#pragma once
#include <memory>
#include "../src/HyphaIvoryAltFace.h"

// The inputs below are accepted presentation facts, never an audio file or host session.
namespace ivory_reference_facts_contract
{
namespace alt = hybrid_vu::ivory_alt;
namespace ivory = hybrid_vu::ivory;

inline void verify (const std::shared_ptr<const metric_face::MetricChassisPair>& bank)
{
    using observatory::Role;
    using meter_material::Material;
    constexpr int width = 900, height = 600;
    text_style::ShownTextLog shown;
    juce::StringArray failures;
    const auto saw = [&] (const juce::String& word) {
        for (const auto& text : shown.texts())
            if (text.contains (word)) return true;
        return false;
    };
    const auto expect = [&] (bool okay, const juce::String& name) {
        if (okay) return;
        failures.add (name);
        std::cerr << "Ivory reference facts missing: " << name << '\n';
    };
    const auto luSaw = [&] (observatory::View& view, const juce::String& word) {
        for (const auto& box : view.lu().textForTest())
            if (box.text.contains (word)) return true;
        return saw (word);
    };
    const auto draw = [&] (observatory::View& view) { shown.clear(); return render (view); };
    const auto roi = [] (juce::Point<float> p) { return juce::Rectangle<int> (9, 9).withCentre (p.roundToInt()); };
    for (auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (lang);
        const auto suffix = juce::String (lang == i18n::Language::japanese ? " JA" : " EN");
        const std::unique_ptr<observatory::View> postHeap (new observatory::View(Role::post, bank));
        auto& post = *postHeap;
        metric_text_contract::prepare (post, Role::post, width, Face::lu);
        auto values = meter();
        values.lufs_m = -15.0; values.lufs_s = -15.0; values.lufs_i = -21.0;
        post.setMeterSnapshot (values, true);
        post.lu().restore (true, lu_needle::Window::momentary);
        auto facts = reference(); facts.song = "Synthetic Cue"; facts.role = "B";
        facts.zeroLufs = -18.0; facts.playedOffsetLu = 3.0;
        post.lu().setFacts (facts);
        check (post.luFaceShown(), "the POST LU probe is actually on LU");
        auto context = presentation::forEditor (width, height);
        context.referenceCompact = true; // Same exact layout context as the real LU painter.
        const auto line = std::ceil (labelFont (context, typography::TextRole::legend, typography::Composition::instrument).getHeight());
        const auto plate = alt::layout (post.getLocalBounds(), Role::post, line).plates[0];
        for (auto material : { Material::glass, Material::ivory })
        {
            post.setMeterMaterial (material);
            const auto zero = draw (post);
            const auto explainsMono = luSaw (post, "MONO +3.0");
            if (material == Material::glass)
            {
                check (luSaw (post, "M 0.0"), "glass reads the -15.0 LUFS input at the played reference zero");
                check (explainsMono, "the established glass comparison explains the mono correction");
            }
            else
            {
                const auto dialPoint = plate.map (ivory::radial (ivory::angleDegrees (lu_needle::normalized (0.0)), 93.0f));
                auto offZero = values; offZero.lufs_m = -21.0;
                post.setMeterSnapshot (offZero, true); const auto off = draw (post);
                post.setMeterSnapshot (values, true); const auto again = draw (post);
                check (differences (zero, off, roi (dialPoint)) > 0 && differences (zero, again, roi (dialPoint)) == 0,
                       "ivory's actual needle returns to the played zero at -15.0 LUFS");
                expect (explainsMono, "LU explains the same mono correction" + suffix);
            }
        }

        const auto missingHere = text_style::shownText ("REF: NO VALUE HERE");
        post.setMeterMaterial (Material::glass);
        facts.samePlace = lu_needle::SamePlace::noValueHere;
        post.lu().setFacts (facts); draw (post);
        check (luSaw (post, missingHere), "the glass comparison actually paints the missing FOLLOW A reason");
        post.setMeterMaterial (Material::ivory);
        const auto refPoint = roi (plate.map (ivory::radial (ivory::angleDegrees (lu_needle::normalized (6.0)), 98.0f)));
        facts.samePlace = lu_needle::SamePlace::shown; facts.samePlaceLufs = -9.0;
        post.lu().setFacts (facts); const auto inRange = draw (post);
        check (!saw (missingHere), "a real FOLLOW A value has no missing reason");
        facts.samePlace = lu_needle::SamePlace::noValueHere; facts.samePlaceLufs = lu_needle::nan;
        post.lu().setFacts (facts); const auto outOfRange = draw (post);
        expect (luSaw (post, missingHere), "LU explains FOLLOW A out-of-range" + suffix);
        check (differences (inRange, outOfRange, refPoint) > 0, "the actual FOLLOW A needle leaves its dial position");
        facts.samePlace = lu_needle::SamePlace::shown; facts.samePlaceLufs = -9.0;
        post.lu().setFacts (facts); const auto back = draw (post);
        check (!saw (missingHere) && differences (inRange, back, refPoint) == 0,
               "return inside the measured range restores the actual needle, not the reason");

        const std::unique_ptr<observatory::View> preHeap (new observatory::View(Role::pre, bank));
        auto& pre = *preHeap;
        metric_text_contract::prepare (pre, Role::pre, width, Face::lu);
        pre.setMeterSnapshot (values, true);
        pre.lu().restore (true, lu_needle::Window::momentary);
        facts.role.clear(); facts.samePlace = lu_needle::SamePlace::off; facts.samePlaceLufs = lu_needle::nan;
        pre.lu().setFacts (facts);
        check (pre.luFaceShown(), "the PRE LU probe is actually on LU");
        for (auto material : { Material::glass, Material::ivory })
        {
            pre.setMeterMaterial (material);
            facts.band = {}; pre.lu().setFacts (facts); const auto before = draw (pre);
            const auto i = luSaw (pre, "I -6.0");
            facts.band = { -26.0, -20.0 }; pre.lu().setFacts (facts); const auto after = draw (pre);
            const auto band = differences (before, after, before.getBounds()) > 0;
            if (material == Material::glass)
                check (i && band, "the glass PRE paints non-M session I and its admitted set band");
            else
            {
                expect (i, "PRE LU paints its own Integrated result distinct from M" + suffix);
                expect (band, "PRE LU paints the admitted set band" + suffix);
            }
        }
        for (auto face : { Face::psr, Face::crest })
        {
            pre.setMetricFace (face);
            check (pre.metricFaceActive(), "PRE metric band probe is on the requested face");
            for (auto material : { Material::glass, Material::ivory })
            {
                pre.setMeterMaterial (material);
                Frame frame; frame.face = face; frame.status = Status::ready; frame.ownIsPre = true;
                frame.median = 12.0; frame.own = 14.0; frame.song = "Synthetic Cue";
                pre.setMetricFrame (frame); const auto before = draw (pre);
                frame.band = { 2.0, 6.0 }; pre.setMetricFrame (frame); const auto after = draw (pre);
                const auto band = differences (before, after, before.getBounds()) > 0;
                if (material == Material::glass)
                    check (band, "glass PRE metrics already paint the admitted set band");
                else
                    expect (band, "PRE " + juce::String (metric_needle::label (face)) + " paints the admitted set band" + suffix);
            }
        }
        for (auto* view : { &pre, &post })
        {
            const bool isPre = view == &pre;
            const auto side = juce::String (isPre ? "PRE" : "POST");
            view->setMetricFace (Face::psr);
            check (view->metricFaceActive(), "state headline probe is on real PSR");
            for (auto material : { Material::glass, Material::ivory })
            {
                view->setMeterMaterial (material);
                Frame frame; frame.face = Face::psr; frame.status = Status::measuring; frame.ownIsPre = isPre;
                frame.median = 12.0; frame.own = 14.0; frame.pre = 11.0; frame.song = "Synthetic Cue";
                view->setMetricFrame (frame); draw (*view);
                const auto waiting = saw (text_style::shownText ("PREPARING"))
                    && !saw ("0 = 12.00") && saw ("Synthetic Cue");
                frame.status = Status::unavailable; frame.reason = "read_failed";
                view->setMetricFrame (frame); draw (*view);
                const auto unavailable = saw (text_style::shownText ("UNAVAILABLE")) && !saw ("0 = 12.00");
                frame.status = Status::ready; frame.reason = {};
                view->setMetricFrame (frame); draw (*view);
                check (saw ("0 = 12.00") && saw ("Synthetic Cue") && !saw (text_style::shownText ("PREPARING")),
                       "a ready PSR reference paints its own signed basis and original title");
                if (material == Material::glass)
                    check (waiting && unavailable, "glass distinguishes preparing, unavailable and ready");
                else
                {
                    expect (waiting, side + " PSR paints its localized preparing state and the original song" + suffix);
                    expect (unavailable, side + " PSR paints its localized unavailable state without a false zero" + suffix);
                }
            }
        }
    }
    check (failures.isEmpty(), "ivory and glass must convey the same admitted reference facts");
}
}

#pragma once
// Two QUICK lists on one figure: what the window claims, and what it must not claim.
#include "../src/measure/AutoComparisonCurves.h"
#include "AutoResponseHeroCases.h"

namespace hypha::tests::auto_comparison_curves
{
using namespace measure_face;
using namespace measure_face::auto_comparison;
inline AutoSnapshot second (AutoSnapshot list, std::uint64_t run)
{
    list.run = list.autoObservedRun = run;
    for (auto& p : list.points) p.selection.origin.run = run;
    return list;
}
inline Result levels (const std::vector<std::pair<double, double>>& changes)
{
    Result out;
    out.state = Result::State::ready;
    for (const auto& [input, delta] : changes)
        out.rows.push_back ({ { 12, 0, 3, "L/R", Category::dynamics, Unit::dB, 1000., input, 48000, 0, input }, input > -20. ? -1. : 0., delta + (input > -20. ? -1. : 0.), delta });
    return out;
}
inline std::array<double, 31> raised (const std::array<double, 31>& db, double by)
{
    auto out = db;
    for (auto& v : out) v += by;
    return out;
}
inline bool said (const CurvePair& p, const char* words) { return comparisonSentence (p) == juce::String::fromUTF8 (words); }

inline void verify()
{
    using ::require;
    namespace cases = response_hero_cases;
    const i18n::ScopedLanguage kept_ (i18n::current());
    const auto kept = curveOf (cases::quickList (cases::bellDb, cases::bellTones));
    const auto flatA = curveOf (cases::quickList (cases::compressorDb, cases::compressorTones));
    const auto run = [] (const std::array<double, 31>& db, const std::array<double, 9>& tones) { return curveOf (second (cases::quickList (db, tones), 52)); };
    const auto even = levels ({ { -12., 6. }, { -48., 6. }, { -24., 6. } }), none = levels ({ { -24., 0. }, { -6., 0. } });
    KIRIN_REQUIRE (! kept.empty() && kept.figure.planned == 31);

    // One gain everywhere, and the level row sorted by input.
    const auto louder = pairCurves (flatA, run (raised (cases::compressorDb, 6.), cases::compressorTones), even);
    KIRIN_REQUIRE (louder && louder->everyFrequency && louder->flat() && louder->levels.size() == 3 && louder->levels.front().input == -48.);
    i18n::setCurrent (i18n::Language::japanese);
    KIRIN_REQUIRE (said (*louder, u8"B は A より、測定したどの周波数も 6.00 dB 大きくなりました。"));
    // A frequency only one of them has: the claim about every frequency goes away.
    auto holed = cases::compressorDb;
    holed[12] = std::numeric_limits<double>::quiet_NaN();
    const auto partial = pairCurves (flatA, run (holed, cases::compressorTones), none);
    KIRIN_REQUIRE (partial && ! partial->everyFrequency && partial->difference.size() == 30);
    KIRIN_REQUIRE (said (*partial, u8"比較できた周波数では、A と B の差は 0.0 dB です。"));
    // A list saved before the added points against one with them, in either order: only what both read is compared.
    const auto older = curveOf (cases::added_points::list (false)), newer = curveOf (second (cases::added_points::list (true), 52));
    for (const auto& mixed : { pairCurves (older, newer, none), pairCurves (newer, older, none) })
    {
        KIRIN_REQUIRE (mixed && ! mixed->everyFrequency && mixed->difference.size() == 31 && mixed->flat());
        KIRIN_REQUIRE (said (*mixed, u8"比較できた周波数では、A と B の差は 0.0 dB です。"));
    }
    // A bell against nothing: the frequency that owns the difference is named.
    const auto bell = pairCurves (flatA, run (cases::bellDb, cases::bellTones), none);
    KIRIN_REQUIRE (bell && ! bell->flat() && std::abs (bell->largest()->hz - 1000.) < 1.);
    KIRIN_REQUIRE (said (*bell, u8"差が一番大きいのは 1 kHz です。B は A より 5.95 dB 大きくなりました。"));
    // The same curve with a changed compressor is not "the same".
    const auto harder = pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), levels ({ { -24., 0. }, { -6., -3.2 } }));
    KIRIN_REQUIRE (harder && harder->byLevel() && ! bell->byLevel() && harder->toneHz == 1000. && said (*harder, u8"入力 −6.0 dBFS の時、1 kHz で B は A より 3.20 dB 小さくなりました。周波数特性の線は同じです。"));
    const auto same = pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), none);
    KIRIN_REQUIRE (same && said (*same, u8"音量の差はありません。測定したどの周波数も 0.0 dB です。"));
    // A quiet tone only one of them has a value at: no word may say that no level differs.
    auto gated = none;
    ++gated.cards[static_cast<std::size_t> (Category::dynamics)].unavailable;
    const auto missed = pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), gated);
    KIRIN_REQUIRE (missed && said (*missed, u8"周波数特性の線は同じです。比較できなかった入力レベルがあります。"));
    // The delay is no level: it is said beside it, and a hundredth of a sample is not a change.
    const auto delayed = [&] (double by) {
        auto rows = none;
        rows.rows.push_back ({ { 10, 0, 3, "L", Category::delay, Unit::samples, 20., -18., 131072 }, 0., by, by });
        return pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), rows);
    };
    const auto later = delayed (64.), earlier = delayed (-0.5), still = delayed (0.02);
    KIRIN_REQUIRE (later && said (*later, u8"音量の差はありません。測定したどの周波数も 0.0 dB です。遅延は、B が A より 64.00 samples 長くなりました。"));
    KIRIN_REQUIRE (earlier && comparisonSentence (*earlier).endsWith (juce::String::fromUTF8 (u8"遅延は、B が A より 0.50 samples 短くなりました。")));
    KIRIN_REQUIRE (still && comparisonSentence (*still) == comparisonSentence (*same));
    // A delay read only to about a sample is said that way, and a difference inside that doubt is not said.
    for (const bool first : { true, false })
    {
        auto about = *later, near = *earlier;
        (first ? about.a : about.b).wholeDelay = true; near.a.wholeDelay = true; near.laterSamples = 1.4;
        KIRIN_REQUIRE (comparisonSentence (about).endsWith (juce::String::fromUTF8 (u8"遅延は、B が A より 約 64 samples 長くなりました。")));
        KIRIN_REQUIRE (comparisonSentence (near) == comparisonSentence (*same));
    }
    auto roughList = cases::quickList (cases::compressorDb, cases::compressorTones);
    auto sync = roughList.points.front(); sync.selection.recipeCode = 10; sync.levels.emplace(); roughList.points.push_back (sync);
    KIRIN_REQUIRE (! curveOf (roughList).wholeDelay);
    (*roughList.points.back().levels)[0][1] = 1.;
    KIRIN_REQUIRE (curveOf (roughList).wholeDelay && ! curveOf (roughList).empty());
    // One tone left with a single level and a change of its own: not "no difference".
    auto alone = none;
    alone.rows.push_back ({ { 11, 0, 3, "L", Category::amplitude, Unit::dB, 100., -24., 48000 }, 0., -4., -4. });
    const auto hidden = pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), alone);
    KIRIN_REQUIRE (hidden && hidden->levels.size() == 2 && said (*hidden, u8"周波数特性の線は同じです。"));
    // One gain, but not every frequency in both: no single place is called the largest.
    const auto partGain = pairCurves (flatA, run (raised (holed, 6.), cases::compressorTones), none);
    KIRIN_REQUIRE (partGain && partGain->flat() && ! partGain->everyFrequency && said (*partGain, u8"比較できた周波数では、B は A より 6.00 dB 大きくなりました。"));
    auto partBell = cases::bellDb;
    partBell[3] = std::numeric_limits<double>::quiet_NaN();
    const auto partPeak = pairCurves (flatA, run (partBell, cases::bellTones), none);
    KIRIN_REQUIRE (partPeak && said (*partPeak, u8"比較できた周波数では、差が一番大きいのは 1 kHz です。B は A より 5.95 dB 大きくなりました。"));
    // The curves are the left's. Once the right of either list reads otherwise, the sentence says whose it is.
    auto uneven = second (cases::quickList (cases::compressorDb, cases::compressorTones), 52);
    KIRIN_REQUIRE (uneven.points.back().selection.recipeCode == 33);
    uneven.points.back().spectrum[17][2] = 3.;
    const auto oneSide = pairCurves (flatA, curveOf (uneven), none), otherWay = pairCurves (curveOf (uneven), flatA, none);
    KIRIN_REQUIRE (oneSide && said (*oneSide, u8"左（L）：音量の差はありません。測定したどの周波数も 0.0 dB です。"));
    KIRIN_REQUIRE (otherWay && comparisonSentence (*otherWay) == comparisonSentence (*oneSide));
    auto everything = levels ({ { -48., 5.95 }, { -24., 5.95 }, { -6., 8. } });
    everything.rows.push_back ({ { 10, 0, 3, "L", Category::delay, Unit::samples, 20., -18., 131072 }, 0., -1024., -1024. });
    const auto longest = pairCurves (curveOf (uneven), run (partBell, cases::bellTones), everything);
    // A level the sweep did not run at says something else: the sentence says it too, and never calls a smaller one the largest.
    const auto turned = pairCurves (flatA, run (raised (cases::compressorDb, 2.), cases::compressorTones), levels ({ { -48., 2. }, { -24., 2. }, { 0., -4. } }));
    KIRIN_REQUIRE (turned && turned->levelOwnsMost() && said (*turned, u8"B は A より、測定したどの周波数も 2.00 dB 大きくなりました。入力 0.0 dBFS の時、1 kHz の差（B − A）は −4.00 dB です。"));
    const auto deeper = pairCurves (flatA, run (cases::bellDb, cases::bellTones), levels ({ { -48., 5.95 }, { -24., 5.95 }, { -6., 8. } }));
    KIRIN_REQUIRE (deeper && said (*deeper, u8"周波数ごとの差は 1 kHz が一番大きく、B は A より 5.95 dB 大きくなりました。入力 −6.0 dBFS の時、1 kHz の差（B − A）は +8.00 dB です。"));
    const auto fades = pairCurves (flatA, run (raised (cases::compressorDb, 6.), cases::compressorTones), levels ({ { -48., 6. }, { -24., 6. }, { 0., 0. } }));
    KIRIN_REQUIRE (fades && ! fades->levelOwnsMost() && said (*fades, u8"B は A より、測定したどの周波数も 6.00 dB 大きくなりました。入力 0.0 dBFS の時、1 kHz の差（B − A）は 0.00 dB です。"));
    // A difference the digits show below the figure is never smaller than "the largest" above it.
    auto third = cases::compressorDb;
    third[17] += 0.3;
    const auto close = pairCurves (flatA, run (third, cases::compressorTones), levels ({ { -48., 0.3 }, { -24., 0.3 }, { -6., 0.39 } }));
    KIRIN_REQUIRE (close && ! close->levelOwnsMost() && comparisonSentence (*close).startsWith (juce::String::fromUTF8 (u8"周波数ごとの差は ")));
    // Curves with a gap match only where both were measured, and one level per tone is not "the same".
    const auto gap = pairCurves (flatA, run (holed, cases::compressorTones), levels ({ { -24., 0. }, { -6., -3.2 } }));
    KIRIN_REQUIRE (gap && said (*gap, u8"入力 −6.0 dBFS の時、1 kHz で B は A より 3.20 dB 小さくなりました。比較できた周波数では、周波数特性の線は同じです。"));
    const auto lone = pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), levels ({ { -6., -4. } }));
    KIRIN_REQUIRE (lone && lone->levels.empty() && said (*lone, u8"周波数特性の線は同じです。"));
    // Thirteen levels in eight columns: the one the sentence names keeps its own.
    std::vector<std::pair<double, double>> many;
    for (int i = 0; i < 13; ++i) many.push_back ({ -36. + 3. * i, i == 8 ? -3. : 0. });
    const auto crowded = pairCurves (flatA, run (cases::compressorDb, cases::compressorTones), levels (many));
    KIRIN_REQUIRE (crowded && crowded->levels.size() == 13 && crowded->rowLevels().size() == 8);
    const auto columns = crowded->rowLevels();
    KIRIN_REQUIRE (columns.front()->input == -36. && columns.back()->input == 0.
                   && std::count (columns.begin(), columns.end(), crowded->spokenLevel()) == 1
                   && std::is_sorted (columns.begin(), columns.end(), [] (const auto* x, const auto* y) { return x->input < y->input; }));
    // The place is a point that was measured, never its neighbour ten hertz away.
    const std::vector<std::pair<double, const char*>> places { { 20., "20 Hz" }, { 24.9, "24.9 Hz" }, { 31.5, "31.5 Hz" }, { 62.99, "63 Hz" }, { 101., "101 Hz" }, { 125., "125 Hz" }, { 315., "315 Hz" },
                                    { 999.76, "1 kHz" }, { 1016., "1.02 kHz" }, { 12500., "12.5 kHz" }, { 20000., "20 kHz" } };
    for (const auto& [hz, name] : places)
        KIRIN_REQUIRE (measuredPlaceText (hz) == name);
    KIRIN_REQUIRE (! louder->otherLevel() && ! bell->otherLevel() && ! harder->otherLevel() && ! same->otherLevel());
    // Another level, length or channel is another sweep.
    auto other = run (cases::bellDb, cases::bellTones);
    other.basis.segments.front().peakDbfs = -12.;
    KIRIN_REQUIRE (! pairCurves (kept, other, none) && ! pairCurves (kept, Curve {}, none));
    i18n::setCurrent (i18n::Language::english);
    KIRIN_REQUIRE (said (*louder, "At each frequency measured, B is 6.00 dB louder than A."));
    KIRIN_REQUIRE (said (*bell, "The largest difference is at 1 kHz: B is 5.95 dB louder than A."));
    KIRIN_REQUIRE (said (*oneSide, "Left (L): No level difference: 0.0 dB at every frequency measured."));
    KIRIN_REQUIRE (said (*deeper, u8"Across frequency, the largest difference is at 1 kHz: B is 5.95 dB louder than A. With input at −6.0 dBFS, the difference (B - A) at 1 kHz is +8.00 dB."));

    // Every word fits, and the figure keeps its place inside the window at both languages.
    for (const auto language : { i18n::Language::japanese, i18n::Language::english })
    for (const auto* shown : { &*bell, &*deeper, &*gap, &*crowded, &*longest })
    {
        i18n::setCurrent (language);
        juce::Component owner;
        owner.setSize (900, 600);
        CurvesWindow window (*shown, owner);
        KIRIN_REQUIRE (window.getWidth() <= 888 && window.getHeight() <= 588);
        const auto figure = window.shownFigure().getBounds();
        KIRIN_REQUIRE (figure.getWidth() == CurvesFigure::width && figure.getHeight() >= CurvesFigure::height - 48
            && window.getLocalBounds().contains (figure)
            && ! figure.intersects (window.shownWords().getBounds()) && ! figure.intersects (window.getButton (0)->getBounds()));
    }
}
inline int draw (const juce::File& folder)
{
    using ::require;
    namespace cases = response_hero_cases;
    const i18n::ScopedLanguage kept_ (i18n::current());
    KIRIN_REQUIRE (folder.createDirectory().wasOk());
    std::array<double, 31> cut {};
    for (std::size_t i = 0; i < cut.size(); ++i)
        cut[i] = cases::added_points::bell (cases::sweepHz[i], 1000., 1., 3.) + cases::added_points::bell (cases::sweepHz[i], 200., 1.2, -4.);
    const auto flat = curveOf (cases::quickList (cases::compressorDb, cases::compressorTones));
    const auto even = levels ({ { -60., 6. }, { -48., 6. }, { -36., 6. }, { -24., 6. }, { -18., 6. }, { -12., 6. }, { -6., 6. }, { 0., 6. } });
    const auto comp = levels ({ { -60., 0. }, { -48., 0. }, { -36., 0. }, { -24., 0. }, { -18., -0.42 }, { -12., -1.86 }, { -6., -3.2 }, { 0., -4.71 } });
    const std::array<std::pair<const char*, std::optional<CurvePair>>, 4> cases_ {{
        { "level", pairCurves (flat, curveOf (second (cases::quickList (cases::bellDb, cases::bellTones), 52)), levels ({ { -48., 5.95 }, { -24., 5.95 }, { -6., 8. } })) },
        { "eq", pairCurves (curveOf (cases::quickList (cases::bellDb, cases::bellTones)), curveOf (second (cases::quickList (cut, cases::bellTones), 52)), levels ({ { -24., -2.95 }, { -12., -2.95 }, { 0., -2.95 } })) },
        { "gain", pairCurves (curveOf (cases::quickList (raised (cases::compressorDb, -6.), cases::compressorTones)), curveOf (second (cases::quickList (cases::compressorDb, cases::compressorTones), 52)), even) },
        { "comp", pairCurves (flat, curveOf (second (cases::quickList (cases::compressorDb, cases::compressorTones), 52)), comp) } }};
    for (const auto& [name, pair] : cases_)
        for (const auto language : { i18n::Language::japanese, i18n::Language::english })
        {
            KIRIN_REQUIRE (pair.has_value());
            i18n::setCurrent (language);
            juce::Component owner;
            owner.setSize (900, 600);
            CurvesWindow window (*pair, owner);
            const auto image = window.createComponentSnapshot (window.getLocalBounds(), true, 2.f);
            auto stream = folder.getChildFile (juce::String (name) + (language == i18n::Language::japanese ? "-ja.png" : "-en.png")).createOutputStream();
            KIRIN_REQUIRE (stream && juce::PNGImageFormat().writeImageToStream (image, *stream));
        }
    return 0;
}
}

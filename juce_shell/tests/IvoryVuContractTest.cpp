#include "IvoryVuContractTest.h"
#include "IvoryMeasuredTextContract.h"
#include "IvoryVuReviewed07.h"
#include "../src/HyphaVuLayerCache.h"
#include "../src/HyphaObservatoryView.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace hypha::tests::ivory_vu_contract
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Hybrid VU contract failed at line " << line << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}
}
#define KIRIN_HYBRID_VU_REQUIRE(expression) require ((expression), #expression, __LINE__)

bool compareReviewedIvoryStaticArt (const hybrid_vu::State& state)
{
    verifyMeasuredSongPaint ([] (bool ok, const char* label) { require (ok, label, __LINE__); });
    bool agrees = true;
    for (const auto preset : observatory::sizePresets)
    for (const auto scale : { 1, 2 })
    {
        const juce::Rectangle<int> bounds (0, 0, preset.width, preset.height);
        juce::Image previous (juce::Image::ARGB, preset.width * scale, preset.height * scale, true);
        juce::Image candidate (juce::Image::ARGB, previous.getWidth(), previous.getHeight(), true);
        {
            juce::Graphics g (previous); g.addTransform (juce::AffineTransform::scale (static_cast<float> (scale)));
            hybrid_vu::ivory_reviewed_07::paintStatic (g, bounds, state);
        }
        {
            juce::Graphics g (candidate); g.addTransform (juce::AffineTransform::scale (static_cast<float> (scale)));
            hybrid_vu::paintVuStatic (g, bounds, state);
            hybrid_vu::paintDialLayer (g, bounds, state, false);
        }
        // Map the frozen artwork paths into physical pixels. A 2 px band may
        // catch edge rasterisation only; it does not exempt the paper or text.
        struct Edge { juce::Rectangle<float> box; float radius; };
        std::vector<Edge> edges;
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto plate = hybrid_vu::ivory::plate (bounds, channel);
            if (plate.area.isEmpty()) continue;
            const auto add = [&] (juce::Rectangle<float> box, float radius) {
                const auto mapped = plate.map (box);
                const auto k = static_cast<float> (scale);
                edges.push_back ({ { mapped.getX() * k, mapped.getY() * k,
                                     mapped.getWidth() * k, mapped.getHeight() * k }, radius * plate.scale() * k });
            };
            const juce::Rectangle<float> outer { 0, 0, hybrid_vu::ivory::faceWidth, hybrid_vu::ivory::faceHeight };
            const auto window = hybrid_vu::ivory::window;
            add (outer, 15.0f);
            add (outer.reduced (0.65f), 14.5f);
            add (window.expanded (7.0f), 15.0f);
            add (window.expanded (1.5f), 10.5f);
            add (window, 9.0f);
        }
        const auto isEdgePixel = [&edges] (int x, int y) {
            for (const auto& edge : edges)
            {
                const auto rect = edge.box;
                const auto r = edge.radius;
                const auto dx = std::abs (x + 0.5f - rect.getCentreX()) - rect.getWidth() * 0.5f + r;
                const auto dy = std::abs (y + 0.5f - rect.getCentreY()) - rect.getHeight() * 0.5f + r;
                const auto distance = std::hypot (std::max (0.0f, dx), std::max (0.0f, dy))
                    + std::min (0.0f, std::max (dx, dy)) - r;
                if (std::abs (distance) <= 2.0f) return true;
            }
            return false;
        };
        std::uint64_t outsideSum = 0, outsidePixels = 0, edgePixels = 0;
        int outsideMax = 0, edgeMax = 0, outsideX = 0, outsideY = 0, edgeX = 0, edgeY = 0;
        for (int y = 0; y < previous.getHeight(); ++y)
            for (int x = 0; x < previous.getWidth(); ++x)
            {
                const auto a = previous.getPixelAt (x, y), b = candidate.getPixelAt (x, y);
                const auto d = juce::jmax (std::abs (int (a.getRed()) - int (b.getRed())),
                    std::abs (int (a.getGreen()) - int (b.getGreen())),
                    std::abs (int (a.getBlue()) - int (b.getBlue())),
                    std::abs (int (a.getAlpha()) - int (b.getAlpha())));
                if (isEdgePixel (x, y))
                {
                    ++edgePixels;
                    if (d > edgeMax) { edgeMax = d; edgeX = x; edgeY = y; }
                }
                else
                {
                    ++outsidePixels;
                    outsideSum += static_cast<std::uint64_t> (d);
                    if (d > outsideMax) { outsideMax = d; outsideX = x; outsideY = y; }
                }
            }
        const auto mean = outsidePixels > 0 ? static_cast<double> (outsideSum) / outsidePixels : 0.0;
        std::cout << "ivory_reviewed_07 width=" << preset.width << " scale=" << scale
                  << " outside_max=" << outsideMax << " outside_mean=" << mean << " outside_at=" << outsideX << ',' << outsideY
                  << " edge_max=" << edgeMax << " edge_at=" << edgeX << ',' << edgeY << " edge_pixels=" << edgePixels << std::endl;
        agrees = edgePixels > 0 && outsidePixels > edgePixels && outsideMax <= 8 && mean <= 1.0 && edgeMax <= 110 && agrees;
    }
    return agrees;
}

// One synthetic native measurement per stage. Direct primitive samples are reported separately
// from full/cached results: the latter also include background and composition costs.
void profileIvoryStaticStages (juce::Rectangle<int> bounds, const hybrid_vu::State& state, float scale)
{
    using namespace hybrid_vu::ivory;
    constexpr std::array<const char*, static_cast<std::size_t> (PaintPart::count)> stageNames {
        "case", "bevel", "paper", "ticks", "letters", "mirror", "reflection", "dome", "needle_shadow", "needle",
        "outer_field", "header_tp_values" };
    std::array<std::array<double, 5>, stageNames.size()> timings {};
    juce::Image image (juce::Image::ARGB, juce::roundToInt (bounds.getWidth() * scale),
                       juce::roundToInt (bounds.getHeight() * scale), true);
    for (std::size_t pass = 0; pass < timings.front().size(); ++pass)
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (scale));
        const auto record = [&] (PaintPart part, auto&& draw)
        {
            const auto started = juce::Time::getMillisecondCounterHiRes();
            draw();
            timings[static_cast<std::size_t> (part)][pass] += juce::Time::getMillisecondCounterHiRes() - started;
        };
        record (PaintPart::field, [&] { hybrid_vu::paintVuStatic (g, bounds, state); });
        for (int c = 0; c < 2; ++c)
            paintPlate (g, plate (bounds, c), record);
        record (PaintPart::values, [&] { hybrid_vu::paintVuDynamic (g, bounds, state); });
        for (int c = 0; c < 2; ++c)
        {
            const auto dial = plate (bounds, c);
            paintNeedle (g, dial, 0.6f, true, record);
            record (PaintPart::reflection, [&] { paintReflection (g, dial); });
            record (PaintPart::dome, [&] { paintDome (g, dial); });
            record (PaintPart::letters, [&] { paintCaptions (g, dial, state, c); });
        }
    }
    std::cout << "ivory_stage_profile scale=" << scale << " units=ms median5 two_plates";
    for (std::size_t i = 0; i < timings.size(); ++i)
    {
        auto& times = timings[i];
        std::sort (times.begin(), times.end());
        std::cout << ' ' << stageNames[i] << '=' << times[times.size() / 2];
    }
    std::cout << std::endl;
}

void measureFramePerformance (const KirinMeterSession& meter, const KirinWatchDisplay& watch)
{
    hybrid_vu::State state { observatory::Role::pre, meter, watch,
        true, true, true, false, false, {}, COL_NORMAL, false,
        presentation::forEditor (900, 600), -18 };
    const juce::Rectangle<int> bounds (0, 0, 900, 600);
    bool frameBudget = true, staticBudget = true;
    double ivoryNeedle[2] {}; // The steady ivory needle frame of this run at scale 2 and 3.
    for (const auto scale : { 1.0f, 1.5f, 2.0f, 3.0f })
    {
      double glassFull = 0.0;
      for (const auto material : { meter_material::Material::glass, meter_material::Material::ivory })
      {
        state.material = material;
        juce::Image image (juce::Image::ARGB, juce::roundToInt (900 * scale),
                           juce::roundToInt (600 * scale), true);
        hybrid_vu::LayerCache cache;
        auto draw = [&] (bool cached, int frame)
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (scale));
            if (cached)
            {
                const auto next = static_cast<float> (frame % 60) / 60.0f;
                const auto previous = static_cast<float> (juce::jmax (0, frame - 1) % 60) / 60.0f;
                auto dirty = hybrid_vu::needleDirtyRegions (bounds, 0, previous, next, material);
                dirty.add (hybrid_vu::needleDirtyRegions (bounds, 1, previous, next, material));
                g.reduceClipRegion (dirty);
                cache.paint (g, bounds, state, scale, next, next);
            }
            else hybrid_vu::paint (g, bounds, state);
        };
        draw (true, 0);
        draw (false, 0);
        // Full and needle frames take turns over seven rounds and the medians are compared, so a
        // pause in one stretch of the run can neither fail the check nor hide a slow return.
        std::vector<double> full, cached;
        for (int round = 0; round < 7; ++round)
        {
            auto begin = juce::Time::getMillisecondCounterHiRes();
            for (int frame = 0; frame < 6; ++frame) draw (false, frame);
            full.push_back ((juce::Time::getMillisecondCounterHiRes() - begin) / 6.0);
            begin = juce::Time::getMillisecondCounterHiRes();
            for (int frame = 0; frame < 12; ++frame) draw (true, round * 12 + frame + 1);
            cached.push_back ((juce::Time::getMillisecondCounterHiRes() - begin) / 12.0);
        }
        std::sort (full.begin(), full.end());
        std::sort (cached.begin(), cached.end());
        const auto before = full[3], after = cached[3];
        std::cout << (material == meter_material::Material::glass ? "glass " : "ivory ") << "scale=" << scale << " full_ms=" << before
                  << " cached_ms=" << after << std::endl;
        // Measured in the same run, so a slow machine slows both: the needle frame must stay a
        // small part of a full redraw (about a tenth when measured; a third still passes).
        frameBudget = (after <= before * 0.35) && frameBudget;
        if (material == meter_material::Material::glass) glassFull = before;
        else
        {
            if (scale > 1.75f) ivoryNeedle[scale > 2.5f ? 1 : 0] = after;
            frameBudget = (after <= glassFull * 0.35) && frameBudget;
            staticBudget = (before <= glassFull * 3.0) && staticBudget;
        }
      }
    }
    state.material = meter_material::Material::ivory;
    for (const auto scale : { 1.0f, 1.5f, 2.0f, 3.0f })
        profileIvoryStaticStages (bounds, state, scale);
    KIRIN_HYBRID_VU_REQUIRE (frameBudget);
    KIRIN_HYBRID_VU_REQUIRE (staticBudget);

    // Use a unique size so neither a populated window cache nor a warmed
    // static-art tile can hide the first work caused by a resize.
    // Supervisor-only follow-up; the original scale-3 150ms result must
    // remain independently reported. The old 3x steady gate is above.
    bool coldOk = true, retainedOk = true;
    for (const int resizeScale : { 2, 3 })
    {
        const auto resized = bounds.withWidth (bounds.getWidth() - (resizeScale == 3 ? 7 : 11));
        juce::Image image (juce::Image::ARGB, resized.getWidth() * resizeScale, resized.getHeight() * resizeScale, true);
        hybrid_vu::LayerCache resizeCache;
        const auto drawResized = [&] (float previous, float next, bool dirtyOnly) {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (resizeScale));
            if (dirtyOnly)
            {
                auto dirty = hybrid_vu::needleDirtyRegions (resized, 0, previous, next, state.material);
                dirty.add (hybrid_vu::needleDirtyRegions (resized, 1, previous, next, state.material));
                g.reduceClipRegion (dirty);
            }
            const auto start = juce::Time::getMillisecondCounterHiRes();
            resizeCache.paint (g, resized, state, resizeScale, next, next);
            return juce::Time::getMillisecondCounterHiRes() - start;
        };
        const auto resizeFirst = drawResized (0.0f, 0.0f, false);
        KIRIN_HYBRID_VU_REQUIRE (resizeCache.staticBuildsForTest() == 1);
        // Every needle position is drawn in five sweeps and judged by its own median, as the
        // steady frames above are: one pause on a shared machine cannot fail a position, and a
        // position that is slow in every sweep still does.
        std::array<double, 21> retainedResize {};
        std::array<std::array<double, 5>, 21> retainedSweeps {};
        for (size_t sweep = 0; sweep < retainedSweeps[0].size(); ++sweep)
            for (size_t i = 0; i < retainedResize.size(); ++i)
            {
                retainedSweeps[i][sweep] = drawResized (static_cast<float> (i) / 24.0f, static_cast<float> (i + 1) / 24.0f, true);
                KIRIN_HYBRID_VU_REQUIRE (resizeCache.staticBuildsForTest() == 1);
            }
        double retainedSampleMax = 0.0;
        for (size_t i = 0; i < retainedResize.size(); ++i)
        {
            std::sort (retainedSweeps[i].begin(), retainedSweeps[i].end());
            retainedResize[i] = retainedSweeps[i][retainedSweeps[i].size() / 2];
            retainedSampleMax = juce::jmax (retainedSampleMax, retainedSweeps[i].back());
        }
        std::sort (retainedResize.begin(), retainedResize.end());
        // The slowest per-position median must stay within the fixed 2 ms budget. The ratio to
        // the steady needle frame and the slowest single sample are reported for diagnosis only.
        constexpr double retainedLimit = 2.0;
        const auto steadyNeedle = ivoryNeedle[resizeScale == 3 ? 1 : 0];
        std::cout << "ivory_resize width=" << resized.getWidth() << " scale=" << resizeScale << " first_ms=" << resizeFirst
                  << " retained_median_ms=" << retainedResize[10] << " retained_max_median_ms=" << retainedResize.back()
                  << " retained_max_sample_ms=" << retainedSampleMax
                  << " retained_to_steady=" << (steadyNeedle > 0.0 ? retainedResize.back() / steadyNeedle : 0.0)
                  << " retained_limit_ms=" << retainedLimit
                  << " first_builds=1 subsequent_builds=0"
                  << " prior_scale3_limit_ms=150"
                  << " supervisor_limit_ms=" << (resizeScale == 3 ? 250 : 130) << std::endl;
        coldOk = (resizeFirst <= (resizeScale == 3 ? 250.0 : 130.0)) && coldOk;
        retainedOk = (retainedResize.back() <= retainedLimit) && retainedOk;
    }
    KIRIN_HYBRID_VU_REQUIRE (retainedOk);
    KIRIN_HYBRID_VU_REQUIRE (coldOk);
}
}

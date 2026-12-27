#include "RunSummaryContractTest.h"

#include "../src/HyphaRunSummary.h"
#include "../src/HyphaTheme.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextStyle.h"

#include <array>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

namespace hypha::tests
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition) return;
    std::cerr << "RUN summary contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}
#define KIRIN_RUN_REQUIRE(expression) require ((expression), #expression, __LINE__)

KirinMeterHistoryEntry point (std::uint64_t generation, std::uint64_t run,
                              std::uint64_t observed, double momentary,
                              double peak, std::uint16_t count = 1,
                              std::uint64_t epoch = 1)
{
    KirinMeterHistoryEntry entry {};
    entry.measurement_epoch = epoch;
    entry.generation = generation;
    entry.run_id = run;
    entry.first_observed_frames = observed;
    entry.last_observed_frames = observed + static_cast<std::uint64_t> (count - 1u) * 4'800u;
    entry.first_timeline_endpoint_samples = static_cast<std::int64_t> (observed);
    entry.last_timeline_endpoint_samples = static_cast<std::int64_t> (entry.last_observed_frames);
    entry.observation_count = count;
    entry.resolution = KIRIN_METER_HISTORY_10_HZ;
    entry.lufs_m = { momentary - 1.0, momentary + 1.0, momentary };
    entry.lufs_s = { momentary - 0.5, momentary + 0.5, momentary };
    entry.true_peak = { peak - 1.0, peak, peak - 0.5 };
    entry.correlation = { 0.7, 0.9, 0.8 };
    entry.psr = { 7.0, 11.0, 9.0 };
    return entry;
}
}

void verifyRunSummaryContract()
{
    std::vector<KirinMeterHistoryEntry> history {
        point (4, 1, 4'800, -20.0, -4.0, 1),
        point (4, 1, 9'600, -10.0, -2.0, 3),
        point (4, 2, 24'000, -16.0, -1.0, 1),
        point (5, 1, 28'800, -14.0, -3.0, 1),
    };
    history[1].clip_event_count[0] = 2;
    history[2].clip_event_count[1] = 1;
    history[3].clip_event_count[5] = 3;
    const auto result = run_summary::summarize (history);
    KIRIN_RUN_REQUIRE (result.exactTimeline);
    KIRIN_RUN_REQUIRE (result.runs.size() == 3u);
    KIRIN_RUN_REQUIRE (result.runs[0].generation == 4u);
    KIRIN_RUN_REQUIRE (result.runs[2].generation == 5u);
    KIRIN_RUN_REQUIRE (result.runs[0].observationCount == 4u);
    KIRIN_RUN_REQUIRE (result.runs[0].clipEvents[0] == 2u);
    KIRIN_RUN_REQUIRE (result.runs[2].clipEvents[5] == 3u);
    KIRIN_RUN_REQUIRE (std::isnan (result.runs[0].momentary.mean));
    std::vector<KirinTimeHistoryEntryV2> typed;
    for (const auto& h:history){
        KirinTimeHistoryEntryV2 row{};row.epoch=h.measurement_epoch;row.generation=h.generation;row.run=h.run_id;
        row.first_observed=h.first_observed_frames;row.last_observed=h.last_observed_frames;
        row.first_endpoint=h.first_timeline_endpoint_samples;row.last_endpoint=h.last_timeline_endpoint_samples;
        row.total_count=h.observation_count;row.resolution=h.resolution;
        for(auto& count:row.valid_count)count=h.observation_count;
        row.ranges[0]={h.lufs_m.min,h.lufs_m.max,h.lufs_m.mean};row.ranges[1]={h.lufs_s.min,h.lufs_s.max,h.lufs_s.mean};
        row.ranges[2]={h.true_peak.min,h.true_peak.max,h.true_peak.mean};row.ranges[3]={h.correlation.min,h.correlation.max,h.correlation.mean};row.ranges[4]={h.psr.min,h.psr.max,h.psr.mean};typed.push_back(row);
    }
    const auto weighted=run_summary::summarizeTyped(typed);
    KIRIN_RUN_REQUIRE (std::abs(weighted.runs[0].momentary.mean-10.*std::log10((.01+3*.1)/4.))<1e-12);
    KIRIN_RUN_REQUIRE (std::abs (result.runs[0].momentary.minimum - -21.0) < 1.0e-12);
    KIRIN_RUN_REQUIRE (std::abs (result.runs[0].momentary.maximum - -9.0) < 1.0e-12);
    KIRIN_RUN_REQUIRE (std::abs (result.runs[0].maximumTruePeak - -2.0) < 1.0e-12);
    KIRIN_RUN_REQUIRE (std::abs (run_summary::durationSeconds (result.runs[0], 48'000.0)
                                 - 0.4) < 1.0e-12);
    run_summary::Summary oneSecond;
    oneSecond.firstObservedFrames = 4'800;
    oneSecond.lastObservedFrames = 48'000;
    KIRIN_RUN_REQUIRE (std::abs (run_summary::durationSeconds (oneSecond, 48'000.0)
                                 - 1.0) < 1.0e-12);

    auto unknown = history;
    for (auto& entry : unknown)
    {
        entry.generation = 4;
        entry.run_id = 1;
        entry.first_timeline_endpoint_samples = std::numeric_limits<std::int64_t>::min();
        entry.last_timeline_endpoint_samples = std::numeric_limits<std::int64_t>::min();
    }
    const auto unknownResult = run_summary::summarize (unknown);
    KIRIN_RUN_REQUIRE (unknownResult.available());
    KIRIN_RUN_REQUIRE (! unknownResult.exactTimeline);
    KIRIN_RUN_REQUIRE (unknownResult.runs.size() == 1u);
    auto incompleteClock = history;
    incompleteClock[0].first_timeline_endpoint_samples = std::numeric_limits<std::int64_t>::min();
    KIRIN_RUN_REQUIRE (! run_summary::summarize (incompleteClock).available());
    auto mixedResolution = history;
    mixedResolution[2].resolution = KIRIN_METER_HISTORY_1_HZ;
    KIRIN_RUN_REQUIRE (! run_summary::summarize (mixedResolution).exactTimeline);
    auto backwards = history;
    backwards[1].first_timeline_endpoint_samples = -1;
    KIRIN_RUN_REQUIRE (! run_summary::summarize (backwards).exactTimeline);
    KIRIN_RUN_REQUIRE (run_summary::visibleRowCount (300) == 1);
    KIRIN_RUN_REQUIRE (run_summary::visibleRowCount (600) == 3);
    KIRIN_RUN_REQUIRE (run_summary::visibleRowCount (900) == 6);
    // 見出しの一文は行に言い切って入る。秒数は区切りの定数と同じ（3 秒）。
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        for (const auto size : { std::array<int, 2> { 300, 200 }, std::array<int, 2> { 900, 600 } })
        {
            const auto font = labelFont (presentation::forEditor (size[0], size[1]), typography::TextRole::status,
                                         typography::Composition::information);
            const auto* sentence = size[0] >= 520 ? run_summary::runHeading : run_summary::runHeadingNarrow;
            KIRIN_RUN_REQUIRE (i18n::hasTranslation (sentence));
            KIRIN_RUN_REQUIRE (i18n::tr (sentence).contains ("3"));
            KIRIN_RUN_REQUIRE (text_style::shownWidth (font, i18n::tr (sentence)) <= static_cast<float> (size[0] - 24));
        }
    }

    juce::Image image (juce::Image::ARGB, 600, 300, true);
    image.clear (image.getBounds(), BG);
    juce::Graphics graphics (image);
    run_summary::paint (graphics, image.getBounds(), result, 48'000.0,
                        presentation::forEditor (600, 400));
    int changed = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            changed += image.getPixelAt (x, y).getARGB() != BG.getARGB();
    KIRIN_RUN_REQUIRE (changed > 1'000);
}
}

#include "CaptureHistoryContractTest.h"
#include "CaptureHistoryDeltaContract.h"

#include "../src/HyphaCaptureHistoryPainter.h"
#include "../src/HyphaCaptureNow.h"
#include "../src/HyphaCaptureHistoryTruePeak.h"
#include "../src/HyphaChainSummaryText.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryContract.h"
#include "../src/HyphaPlayFirstHint.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace hypha::tests
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Capture History contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_CAPTURE_HISTORY_REQUIRE(expression) require ((expression), #expression, __LINE__)

std::vector<KirinMeterHistoryEntry> fixture()
{
    constexpr double peaks[] { -8.0, -2.0, -7.0, -9.0, -5.0, -0.8, -6.0 };
    std::vector<KirinMeterHistoryEntry> result (sizeof (peaks) / sizeof (peaks[0]));
    for (std::size_t index = 0; index < result.size(); ++index)
    {
        auto& entry = result[index];
        entry.generation = 4;
        entry.run_id = index < 4u ? 1u : 2u;
        entry.first_observed_frames = (index + 1u) * 4'800u;
        entry.last_observed_frames = entry.first_observed_frames;
        entry.first_timeline_endpoint_samples = static_cast<std::int64_t> (
            entry.first_observed_frames);
        entry.last_timeline_endpoint_samples = entry.first_timeline_endpoint_samples;
        entry.observation_count = 1;
        entry.resolution = KIRIN_METER_HISTORY_10_HZ;
        entry.clip_event_count[0] = index == 1u ? 1u : 0u;
        entry.clip_event_count[1] = index == 5u ? 2u : 0u;
        const auto loudness = -24.0 + std::sin (static_cast<double> (index)) * 3.0;
        entry.lufs_m = { loudness, loudness, loudness };
        entry.lufs_s = { loudness + 2.0, loudness + 2.0, loudness + 2.0 };
        entry.true_peak = { peaks[index] - 0.5, peaks[index], peaks[index] - 2.0 };
    }
    return result;
}

juce::Image render (const std::vector<KirinMeterHistoryEntry>& history,
                    bool delta,
                    std::optional<std::size_t> hovered = std::nullopt,
                    const KirinMeterSession* meter = nullptr,
                    const KirinChainSnapshot* chain = nullptr,
                    const std::vector<KirinChainPoint>* chainPoints = nullptr,
                    bool mask = false, bool hold = false, int height = 130)
{
    juce::Image image (juce::Image::ARGB, 500, height, true);
    juce::Graphics graphics (image);
    capture_history::paint (graphics, image.getBounds(), history, delta, 48'000.0,
                            presentation::forEditor (500, 333), hovered, hold ? "HOLD" : "", meter,
                            chain, chainPoints, nullptr, nullptr, mask);
    return image;
}

int changedPixels (const juce::Image& first, const juce::Image& second)
{
    KIRIN_CAPTURE_HISTORY_REQUIRE (first.getBounds() == second.getBounds());
    int changed = 0;
    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            changed += first.getPixelAt (x, y).getARGB()
                    != second.getPixelAt (x, y).getARGB();
    return changed;
}

// Pixels of a cool hue. The page is warm except for the cyan family (true peak, the NOW dot).
int coolPixels (const juce::Image& image)
{
    int count = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
        {
            const auto c = image.getPixelAt (x, y);
            count += c.getAlpha() > 0 && c.getBlue() > c.getRed() + 8 ? 1 : 0;
        }
    return count;
}

std::pair<KirinChainSnapshot, std::vector<KirinChainPoint>> chainFixture (double peak)
{
    KirinChainSnapshot snapshot {};
    snapshot.version = KIRIN_CHAIN_VERSION;
    snapshot.revision = 2u;
    snapshot.binding = 3u;
    snapshot.sample_rate = 48'000u;
    snapshot.post_observed = 33'600u;
    snapshot.status = KIRIN_CHAIN_ACTIVE;
    std::vector<KirinChainPoint> points (7u);
    for (std::size_t index = 0; index < points.size(); ++index)
    {
        auto& point = points[index];
        point.pre_generation = point.post_generation = 4u;
        point.pre_run = point.post_run = 2u;
        point.pre_observed = point.post_observed = (index + 1u) * 4'800u;
        point.pre_m = -25.0 + static_cast<double> (index) * 0.1;
        point.post_m = point.pre_m + 1.0;
        point.pre_tp = peak - 0.2;
        point.post_tp = peak;
        point.pre_severity = point.pre_tp > 0.0 ? 3u : point.pre_tp > -1.0 ? 2u : 1u;
        point.post_severity = point.post_tp > 0.0 ? 3u : point.post_tp > -1.0 ? 2u : 1u;
        point.crossing = point.pre_severity == 1u && point.post_severity > 1u ? 3u
                       : point.pre_severity > 1u && point.post_severity == 1u ? 2u
                       : point.pre_severity > 1u && point.post_severity > 1u ? 4u : 1u;
    }
    snapshot.count = static_cast<std::uint32_t> (points.size());
    return { snapshot, points };
}
}

namespace
{
// The current-loudness label shows its whole value at every editor size: the widest values it can
// hold must fit the label without being ellipsized.
void verifyCurrentLabelNeverCutsTheValue()
{
    for (const auto& preset : observatory::sizePresets)
        for (const bool inspection : { false, true })
            for (const auto* text : { "NOW  < -36", "NOW  -35.9", "NOW  +12.0" })
            {
                const auto context = presentation::forEditor (preset.width, preset.height);
                const auto font = monoFont (context, typography::TextRole::readout,
                                            typography::Composition::visualization);
                const auto inner = capture_history::currentLabelWidth (text, inspection, context) - 6.0f;
                KIRIN_CAPTURE_HISTORY_REQUIRE (text_style::ellipsizedText (text, font, inner) == text);
            }
}
}

namespace
{
void verifyLiveReadoutIsolation (const std::vector<KirinMeterHistoryEntry>& history)
{
    capture_history::LiveReadout now;
    auto& newest = history.back();
    now.accept (false, 17, 1, newest.last_observed_frames);
    text_style::ShownTextLog shown;
    const auto seen = [&] (const auto& entries, bool mask, bool hold) {
        shown.clear();
        render (entries, false, std::nullopt, nullptr, nullptr, nullptr, mask, hold);
        return shown.texts();
    };
    const auto text = [] (double value) { return "NOW  " + juce::String (value, 1); };
    KIRIN_CAPTURE_HISTORY_REQUIRE (seen (history, now.mask (false), false).contains (text (newest.lufs_m.mean)));
    now.setIsolation (true);
    KIRIN_CAPTURE_HISTORY_REQUIRE (seen (history, now.mask (false), false).contains ("NOW  ---"));
    KIRIN_CAPTURE_HISTORY_REQUIRE (seen (history, now.mask (false), true).contains ("LAST  " + juce::String (newest.lufs_m.mean, 1)));
    KIRIN_CAPTURE_HISTORY_REQUIRE (! seen (std::vector<KirinMeterHistoryEntry>{}, now.mask (false), false).contains ("NOW  ---"));
    now.setIsolation (false);
    now.accept (false, 17, 1, newest.last_observed_frames); // Retained packet after END.
    KIRIN_CAPTURE_HISTORY_REQUIRE (seen (history, now.mask (false), false).contains ("NOW  ---"));
    auto fresh = history;
    fresh.back().last_observed_frames += 4'800;
    fresh.back().lufs_m = { -19.5, -19.5, -19.5 };
    now.accept (false, 17, 1, fresh.back().last_observed_frames);
    KIRIN_CAPTURE_HISTORY_REQUIRE (seen (fresh, now.mask (false), false).contains (text (-19.5)));
    now.setIsolation (true);
    now.setIsolation (false);
    now.accept (false, 17, 0, fresh.back().last_observed_frames + 4800);
    KIRIN_CAPTURE_HISTORY_REQUIRE (now.mask (false)); // A stale generation must not clear the mask.
    now.accept (false, 17, 2, 4800); // Meter reset advances generation, not the measurement epoch.
    KIRIN_CAPTURE_HISTORY_REQUIRE (! now.mask (false));
}
}

void verifyCaptureHistoryContract()
{
    verifyDeltaHistoryClock ([] (bool ok, const char* message) { require (ok, message, __LINE__); });
    verifyCurrentLabelNeverCutsTheValue();
    static_assert (capture_history::normalizedLoudness (-36.0, false) == 0.0);
    static_assert (capture_history::normalizedLoudness (-18.0, false) == 0.5);
    static_assert (capture_history::normalizedLoudness (0.0, false) == 1.0);
    static_assert (capture_history::normalizedLoudness (-48.0, false) == 0.0);
    const auto history = fixture();
    // A missing PRE observation must leave the previous delta behind as POST advances.
    {
        auto past = fixture();
        for (auto& entry : past) entry.lufs_m = { 6.0, 6.0, 6.0 };
        KirinMeterSession post {};
        post.observed_frames = past.back().last_observed_frames;
        const auto atEnd = render (past, true, std::nullopt, &post, nullptr, nullptr, true);
        post.observed_frames += 5u * 48'000u;
        const auto afterFive = render (past, true, std::nullopt, &post, nullptr, nullptr, true);
        KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (atEnd, afterFive) > 0);
    }
    {
        // 差分が ±12 を超え続ける時は目盛を広げる。1〜3 点だけ超えた時は動かさない。
        const auto reachOf = [] (int all, int beyond, double value)
        {
            capture_history::DeltaReach reach;
            for (int index = 0; index < all; ++index) reach.take (index < beyond ? value : -0.2);
            return reach.value();
        };
        KIRIN_CAPTURE_HISTORY_REQUIRE (reachOf (0, 0, 0.0) == 12.0 && reachOf (600, 0, 0.0) == 12.0);
        KIRIN_CAPTURE_HISTORY_REQUIRE (reachOf (600, 600, -12.0) == 12.0 && reachOf (600, 600, -15.4) == 24.0);
        KIRIN_CAPTURE_HISTORY_REQUIRE (reachOf (600, 600, 30.0) == 48.0 && reachOf (600, 30, -40.0) == 12.0);
        KIRIN_CAPTURE_HISTORY_REQUIRE (reachOf (600, 31, -40.0) == 48.0 && reachOf (3, 3, -40.0) == 12.0);
        auto apart = history;
        for (auto& entry : apart) entry.lufs_m = { -15.4, -15.4, -15.4 };
        text_style::ShownTextLog shown;
        KIRIN_CAPTURE_HISTORY_REQUIRE (render (apart, true).isValid());
        KIRIN_CAPTURE_HISTORY_REQUIRE (shown.texts().contains (text_style::shownText ("+24")) && shown.texts().contains (text_style::shownText ("-24")) && ! shown.texts().contains (text_style::shownText ("-12.0")));
        shown.clear();
        for (auto& entry : apart) entry.lufs_m = { -1.8, -1.8, -1.8 };
        KIRIN_CAPTURE_HISTORY_REQUIRE (render (apart, true).isValid() && shown.texts().contains (text_style::shownText ("+12")) && shown.texts().contains (text_style::shownText ("-12")));
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage locale (language);
        for (const bool delta : { false, true })
        {
            text_style::ShownTextLog shown; shown.enableNativeMetrics();
            KIRIN_CAPTURE_HISTORY_REQUIRE (render ({}, delta).isValid());
            // 差分は今の 2 行。初めての絶対値は、次にする事の 1 文を中央に出す。
            const auto next = i18n::tr (delta ? "Play PRE + POST" : "Play your DAW and the loudness lines appear here.");
            KIRIN_CAPTURE_HISTORY_REQUIRE (shown.texts().joinIntoString ("").removeCharacters (" ")
                .contains (next.removeCharacters (" \n")));
            if (delta)
                for (const auto& row : shown.nativeMetrics())
                    if (row.requested == i18n::tr ("No history yet") || row.requested == next)
                        KIRIN_CAPTURE_HISTORY_REQUIRE (row.required <= row.area.getWidth() && row.sentToPaint == row.requested);
            shown.clear();
            KIRIN_CAPTURE_HISTORY_REQUIRE (render ({}, delta, std::nullopt, nullptr, nullptr, nullptr, false, true).isValid());
            KIRIN_CAPTURE_HISTORY_REQUIRE (! shown.texts().joinIntoString ("").removeCharacters (" ").contains (next.removeCharacters (" \n")));
        }
        // 足元の知らせで図が低くなっても、前半だけの文を残さない。全文か、短い言い方のどちらか。
        // 差の図の短い言い方は、PRE が要る事を落とさない。
        for (const bool difference : { false, true })
        {
            const auto whole = i18n::tr (difference ? "Play with a PRE paired. The difference appears here."
                                                    : "Play your DAW and the loudness lines appear here.").removeCharacters (" \n");
            const auto brief = i18n::tr (difference ? "Play with a PRE paired" : "Play your DAW").removeCharacters (" \n");
            bool usedWhole = false, usedBrief = false;
            // 全文が 2 行になる幅は、言葉と文で違う。1 行だけ入る高さまで縮める。
            for (const int width : { 240, 300, 360 }) for (int height = 64; height >= 26; --height)
            {
                text_style::ShownTextLog shown; shown.enableNativeMetrics();
                juce::Image seat (juce::Image::ARGB, width, height, true);
                juce::Graphics graphics (seat);
                if (difference) play_first::time (graphics, seat.getBounds(), presentation::forEditor (600, 400), true);
                else play_first::level (graphics, seat.getBounds(), presentation::forEditor (600, 400));
                const auto texts = shown.texts().joinIntoString ("").removeCharacters (" \n");
                const bool full = texts == whole;
                KIRIN_CAPTURE_HISTORY_REQUIRE (full || texts == brief);
                usedWhole = usedWhole || full; usedBrief = usedBrief || ! full;
                for (const auto& row : shown.nativeMetrics())
                    if (whole.contains (row.sentToPaint.removeCharacters (" \n")) && row.sentToPaint.length() > 4)
                        KIRIN_CAPTURE_HISTORY_REQUIRE (row.area.getBottom() <= row.clip.getBottom() + 1.0f && row.area.getY() >= row.clip.getY() - 1.0f);
            }
            KIRIN_CAPTURE_HISTORY_REQUIRE (usedWhole && usedBrief);
        }
    }
    {
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        auto silent = history;
        for (auto& entry : silent)
        {
            constexpr auto none = std::numeric_limits<double>::quiet_NaN();
            entry.lufs_m = { none, none, none };
            entry.true_peak = { none, none, none };
        }
        text_style::ShownTextLog shown;
        const auto says = [&] { return shown.texts().contains (juce::String::fromUTF8 (u8"入力信号なし")); };
        KIRIN_CAPTURE_HISTORY_REQUIRE (render (silent, false).isValid() && says());
        shown.clear();
        silent.front().lufs_m = history.front().lufs_m; // 音が残っている間は出さない。
        KIRIN_CAPTURE_HISTORY_REQUIRE (render (silent, false).isValid() && ! says());
    }
    verifyLiveReadoutIsolation (history);
    const auto summary = capture_history::analyseTruePeak (history, 48'000.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (summary.available);
    KIRIN_CAPTURE_HISTORY_REQUIRE (summary.windowMaximumIndex == 5u);
    KIRIN_CAPTURE_HISTORY_REQUIRE (std::abs (summary.windowMaximumDbtp - -0.8) < 1.0e-12);
    KIRIN_CAPTURE_HISTORY_REQUIRE (std::abs (summary.secondsBeforeEnd - 0.1) < 1.0e-12);
    KIRIN_CAPTURE_HISTORY_REQUIRE (summary.eventIndices.size() == 1u);
    KIRIN_CAPTURE_HISTORY_REQUIRE (summary.eventIndices.front() == 5u);
    {
        const i18n::ScopedLanguage english (i18n::Language::english);
        text_style::ShownTextLog shown;
        KIRIN_CAPTURE_HISTORY_REQUIRE (render (history, false).isValid());
        KIRIN_CAPTURE_HISTORY_REQUIRE (shown.texts().contains (juce::String::fromUTF8 (u8"● M LUFS")));
        KIRIN_CAPTURE_HISTORY_REQUIRE (std::any_of (shown.texts().begin(), shown.texts().end(), [] (const auto& line) {
            // 見出しは 1 行: 「max 値 (時刻)」。
            return line.startsWith ("Max ") && line.endsWith (juce::String::fromUTF8 (u8"(−0.1 s)"));
        }));
        shown.clear();
        KIRIN_CAPTURE_HISTORY_REQUIRE (render (history, true).isValid());
        KIRIN_CAPTURE_HISTORY_REQUIRE (shown.texts().contains (juce::String::fromUTF8 (u8"● Δ M LU")));
    }
    auto twoEmphasisExcursions = history;
    twoEmphasisExcursions[1].true_peak.max = -0.5;
    const auto emphasized = capture_history::analyseTruePeak (
        twoEmphasisExcursions, 48'000.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (emphasized.eventIndices.size() == 2u);
    KIRIN_CAPTURE_HISTORY_REQUIRE (emphasized.eventIndices[0] == 1u);
    KIRIN_CAPTURE_HISTORY_REQUIRE (emphasized.eventIndices[1] == 5u);

    auto belowEmphasis = history;
    for (auto& entry : belowEmphasis)
        entry.true_peak.max = juce::jmin (entry.true_peak.max, -1.0);
    const auto below = capture_history::analyseTruePeak (belowEmphasis, 48'000.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (below.available);
    KIRIN_CAPTURE_HISTORY_REQUIRE (below.eventIndices.empty());
    KIRIN_CAPTURE_HISTORY_REQUIRE (std::isfinite (below.windowMaximumDbtp));

    auto justAboveEmphasis = belowEmphasis;
    justAboveEmphasis[3].true_peak.max = -0.999;
    const auto justAbove = capture_history::analyseTruePeak (
        justAboveEmphasis, 48'000.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (justAbove.eventIndices.size() == 1u);
    KIRIN_CAPTURE_HISTORY_REQUIRE (justAbove.eventIndices.front() == 3u);

    auto noPeakFacts = history;
    for (auto& entry : noPeakFacts)
        entry.true_peak = { std::numeric_limits<double>::quiet_NaN(),
                            std::numeric_limits<double>::quiet_NaN(),
                            std::numeric_limits<double>::quiet_NaN() };
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        ! capture_history::analyseTruePeak (noPeakFacts, 48'000.0).available);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        // A window that stays at or below the -1 dBTP event threshold adds nothing: no number,
        // stem or glow (2026-09-24 contract).
        changedPixels (render (belowEmphasis, false), render (noPeakFacts, false)) == 0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (render (justAboveEmphasis, false),
                       render (belowEmphasis, false)) > 20);
    // The stem keeps the measured height on the TP axis, so a higher peak is drawn higher.
    auto higherPeak = justAboveEmphasis;
    higherPeak[3].true_peak.max = -0.2;
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (render (higherPeak, false), render (justAboveEmphasis, false)) > 2);
    // TP stems wear the cyan of the VU TP rail, never the champagne of the M line.
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        // 印は図の上端の短い 2.5×6 の 1 つ（軸と棒は置かない形に変えた）。約 15 画素。
        coolPixels (render (higherPeak, false)) > coolPixels (render (belowEmphasis, false)) + 8);
    // The TP axis covers only where stems live, -1..+3 dBTP: -0.8 and +0.3 stand at least a
    // quarter of the overlay apart, and a peak above +3 rests on the top instead of leaving it.
    {
        namespace tp = capture_history::true_peak;
        const auto overlay = tp::overlayFor ({ 40.0f, 30.0f, 420.0f, 90.0f });
        KIRIN_CAPTURE_HISTORY_REQUIRE (std::abs (tp::yFor (overlay, -1.0) - overlay.getBottom()) < 0.01f);
        KIRIN_CAPTURE_HISTORY_REQUIRE (std::abs (tp::yFor (overlay, 3.0) - overlay.getY()) < 0.01f);
        KIRIN_CAPTURE_HISTORY_REQUIRE (std::abs (tp::yFor (overlay, 7.5) - overlay.getY()) < 0.01f);
        KIRIN_CAPTURE_HISTORY_REQUIRE (
            tp::yFor (overlay, -0.8) - tp::yFor (overlay, 0.3) >= overlay.getHeight() * 0.25f);
    }
    const auto zeroRate = capture_history::analyseTruePeak (history, 0.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (zeroRate.available);
    KIRIN_CAPTURE_HISTORY_REQUIRE (zeroRate.secondsBeforeEnd == 0.0);

    const auto area = juce::Rectangle<int> (0, 0, 500, 130);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        ! capture_history::hitTest (
            area, history, { 250.0f, 10.0f }, 48'000.0).has_value());
    const auto beforeAvailableWindow = capture_history::hitTest (
        area, history, { 250.0f, 65.0f }, 48'000.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (! beforeAvailableWindow.has_value());
    const auto newest = capture_history::hitTest (
        area, history, { 459.9f, 65.0f }, 48'000.0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (newest.has_value());
    KIRIN_CAPTURE_HISTORY_REQUIRE (*newest == history.size() - 1u);

    const auto factual = render (history, false);
    const auto missing = render (noPeakFacts, false);
    auto noClipFacts = history;
    for (auto& entry : noClipFacts)
        entry.clip_event_count[0] = entry.clip_event_count[1] = 0u;
    KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (factual, missing) > 40);
    KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (factual, render (noClipFacts, false)) > 10);
    KirinMeterSession surroundMeter {};
    surroundMeter.channels = 6;
    const std::array<uint8_t, 6> roles {
        KIRIN_CHANNEL_ROLE_LEFT, KIRIN_CHANNEL_ROLE_RIGHT, KIRIN_CHANNEL_ROLE_CENTRE,
        KIRIN_CHANNEL_ROLE_LFE, KIRIN_CHANNEL_ROLE_LEFT_SURROUND,
        KIRIN_CHANNEL_ROLE_RIGHT_SURROUND
    };
    std::copy (roles.begin(), roles.end(), surroundMeter.channel_positions);
    auto surroundClip = noClipFacts;
    surroundClip[3].clip_event_count[5] = 1u;
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (render (noClipFacts, false, std::nullopt, &surroundMeter),
                       render (surroundClip, false, std::nullopt, &surroundMeter)) > 4);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (factual, render (history, false, 5u)) > 40);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (render (history, true), render (noPeakFacts, true)) == 0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (render (history, true), render (noClipFacts, true)) == 0);

    auto [belowChain, belowChainPoints] = chainFixture (-1.2);
    auto [crossingChain, crossingChainPoints] = chainFixture (-0.8);
    auto [strongChain, strongChainPoints] = chainFixture (0.2);
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        chain_action::summaryText (belowChain, belowChainPoints.back(), true)
            .contains ("BOTH<=-1"));
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        chain_action::summaryText (crossingChain, crossingChainPoints.back(), false)
            .contains ("POST>-1"));
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        chain_action::summaryText (strongChain, strongChainPoints.back(), false)
            .contains ("POST>0"));
    const auto drawn = [&] (const KirinChainSnapshot* chain, const std::vector<KirinChainPoint>* points, int height) {
        return render (history, false, std::nullopt, nullptr, chain, points, false, false, height);
    };
    constexpr int tall = 200, low = 130;
    const auto withoutChain = drawn (nullptr, nullptr, tall);
    const auto belowChainImage = drawn (&belowChain, &belowChainPoints, tall);
    const auto crossingImage = drawn (&crossingChain, &crossingChainPoints, tall);
    const auto strongImage = drawn (&strongChain, &strongChainPoints, tall);
    // A low graph keeps its height for the loudness line and shows no band.
    KIRIN_CAPTURE_HISTORY_REQUIRE (
        changedPixels (drawn (nullptr, nullptr, low), drawn (&belowChain, &belowChainPoints, low)) == 0);
    KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (withoutChain, belowChainImage) > 20);
    KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (belowChainImage, crossingImage) > 4);
    KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (crossingImage, strongImage) > 4);
    belowChain.status = KIRIN_CHAIN_AMBIGUOUS;
    KIRIN_CAPTURE_HISTORY_REQUIRE (changedPixels (
        withoutChain, drawn (&belowChain, &belowChainPoints, tall)) == 0);

    auto frozen = history;
    capture_history::retainThrough (frozen, history[4].last_observed_frames);
    KIRIN_CAPTURE_HISTORY_REQUIRE (frozen.size() == 5u);
    capture_history::retainThrough (frozen, 0u);
    KIRIN_CAPTURE_HISTORY_REQUIRE (frozen.empty());
}
}

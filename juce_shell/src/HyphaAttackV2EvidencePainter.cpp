#include "HyphaDisplayNumber.h"
#include "HyphaAttackV2Painter.h"
#include "HyphaAttackStage.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "HyphaLanguage.h"
#include <optional>

namespace hypha::attack_v2
{
namespace
{
juce::String rawInterval (const KirinSnapshotInterval& i)
{
    const auto endpoint = [] (const KirinSnapshotEndpoint& e) {
        return e.kind == KIRIN_ENDPOINT_FINITE ? factNumber (e.value)
            : juce::String::fromUTF8 (e.kind == KIRIN_ENDPOINT_NEGATIVE_INFINITY ? u8"−∞" : u8"+∞"); };
    return juce::String (i.lower.closed ? "[" : "(") + endpoint (i.lower) + ","
        + endpoint (i.upper) + (i.upper.closed ? "]" : ")");
}
}
void paintEvidence (juce::Graphics& g, const Presentation& p, juce::Rectangle<int> area,
                    const presentation::Context& c, int scroll)
{
    const bool capture = c.output == presentation::OutputTarget::capture;
    std::optional<i18n::ScopedLanguage> captureLanguage;
    if (capture) captureLanguage.emplace (i18n::Language::english);
    attack_stage::paint (g, area.toFloat(), 4, 1, false);
    auto inner = area.reduced (6, 0);
    auto header = inner.removeFromTop (18);
    const auto font = capture ? monoFont (c, typography::TextRole::axis, typography::Composition::visualization)
        : minimumLabelFont (monoFont (c, typography::TextRole::axis, typography::Composition::visualization), 12.0f);
    g.setColour (COL_NORMAL);
    if (capture) g.setFont (monoFont (c, typography::TextRole::axis, typography::Composition::visualization));
    else g.setFont (minimumLabelFont (monoFont (c, typography::TextRole::axis, typography::Composition::visualization), 12.0f));
    text_style::drawText (g, capture ? juce::String::fromUTF8 (u8"PAUSED / ESC CLOSE / END: LIVE")
        : i18n::tr ("PAUSED / ESC CLOSE / END: LIVE"),
        header, juce::Justification::centredLeft, false);
    juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (inner);
    int y = inner.getY() - scroll;
    const int lineHeight = juce::roundToInt (typography::resolve (c, typography::TextRole::axis).lineHeight) + 2;
    const auto line = [&] (const juce::String& s) {
        const auto height = std::max (lineHeight, juce::roundToInt (std::ceil (
            text_style::shownWrappedHeight (s, font, inner.getWidth()))));
        text_style::drawLines (g, s, juce::Rectangle<int> (inner.getX(), y, inner.getWidth(), height),
                              juce::Justification::centredLeft, 8); y += height + 2; };
    if (p.previousReadout) line (i18n::tr ("Previous readings shown. Facts below are for the current pass."));
    line (p.header.target == KIRIN_TARGET_DELTA
        ? "Processing change to the same hit: POST - PRE."
        : "Output hit shape and level.");
    if (p.header.band != 0)
        line ("ATT / REL measure the envelope, not compressor settings.");
    // Capture retains the original frozen labels, numerical evidence and layout.
    if (capture)
    {
        line ("Snapshot " + juce::String (p.header.snapshot_revision)
            + " / presentation " + juce::String (p.revision));
        line ("C " + juce::String (p.header.cutoff_sample) + " / V " + juce::String (p.viewport)
            + (p.clock == ClockState::hold ? " HOLD" : " LIVE"));
    }
    if (p.summary && p.summary->newer_unfinished_count > 0)
        line (finishText (KIRIN_FINISH_ACQUIRING) + " " + juce::String (p.summary->newer_unfinished_count));
    const std::array<const char*, 4> labels { "DELAY", "ATT", "REL", "LEVEL" };
    for (std::size_t i = 0; i < 4; ++i)
    {
        const auto& lane = p.lanes[i];
        const auto scope = scopeText (lane, p.live);
        line (juce::String (p.header.band == 0 ? std::array<const char*, 4> { "TRANSIENT", "STRENGTH", "CREST", "SHARPNESS" }[i] : labels[i])
            + (scope.isEmpty() ? juce::String {} : " / " + scope) + " / " + lane.number.value + " " + lane.number.unit);
        const std::array<juce::String, 4> meanings = p.header.band == 0
            ? std::array<juce::String, 4> { "First 30 ms RMS minus body RMS.",
                "First 30 ms RMS level.",
                "Peak minus RMS in the first 30 ms.",
                "Perceptual sharpness over the first 100 ms." }
            : std::array<juce::String, 4> { "POST arrival minus PRE arrival in this band.",
                "Envelope rise time: 10 to 90 percent.",
                "Decay time: peak to -20 dB.",
                "Peak of the band RMS envelope." };
        if (! capture && p.header.band != 0 && i == 0 && p.header.target != KIRIN_TARGET_DELTA)
            line ("DELAY is available only for a PRE and POST comparison.");
        else
            line (meanings[i]);
        if (capture)
            line ("Exact / bound / unknown / pending / N/A: "
                + juce::String (lane.counts[0]) + "/" + juce::String (lane.counts[1]) + "/"
                + juce::String (lane.counts[2]) + "/" + juce::String (lane.counts[3]) + "/" + juce::String (lane.counts[4]));
        else
        {
            const auto counts = evidenceClassCounts (lane.counts);
            if (counts.isNotEmpty()) line (counts);
        }
        if (p.summary)
        {
            const auto& raw = p.summary->lanes[i];
            line (words ("Whole interval ", u8"全打音の範囲：") + (raw.whole_median_available ? rawInterval (raw.whole_interval) : "---"));
            if (raw.exact_count)
                line (words ("Exact median ", u8"確定した打音の中央値：") + factNumber (raw.exact_median)
                    + (lane.scope == Scope::confirmedSubset
                        ? words (" / age ", u8"（") + hypha::display_number::fixedAscii (lane.ageSeconds, 2)
                          + words ("s", u8"秒前）") : juce::String {}));
            for (std::size_t reason = 1; reason < KIRIN_REASON_COUNT; ++reason)
                if (lane.reasons[reason]) line (reasonText (static_cast<std::uint8_t> (reason), true) + " " + juce::String (lane.reasons[reason]));
        }
        if (p.single && p.header.band != 0)
        {
            const auto& raw = p.single->lanes[i];
            if (raw.has_interval) line (words ("Raw interval ", u8"この打音の範囲：") + rawInterval (raw.interval));
            const auto reason = reasonText (lane.reason, true);
            const auto finish = finishText (raw.finish);
            line (reason.isEmpty() || reason == finish ? finish : reason + words (" / ", u8" ／ ") + finish);
            const auto bounds = [capture] (std::int64_t start, std::int64_t end) {
                if (! capture && end <= start) return juce::String::fromUTF8 (u8"—");
                return juce::String (start) + juce::String::fromUTF8 (u8"…") + juce::String (end);
            };
            line (words ("Requested ", u8"指定測定区間：") + bounds (raw.requested_start, raw.requested_end));
            line (words ("Measured ", u8"測定できた区間：") + bounds (raw.actual_start, raw.actual_end));
        }
        if (p.header.band != 0 && lane.resolution > 0)
            line (words ("Resolution ", u8"測定できる細かさ：") + factNumber (lane.resolution) + " "
                + (i == 3 ? p.header.target == KIRIN_TARGET_DELTA ? "dB" : "dBFS" : "ms")
                + (lane.withinResolution ? words (" / Whole within", u8"（差はこの中）") : ""));
    }
    if (capture)
    {
        line ("Source update " + juce::String (p.header.source.generation)
            + " / " + juce::String (p.header.source.sample_rate) + " Hz / " + juce::String (p.header.source.channels) + " ch");
        line ("PRE/POST link " + juce::String (p.header.authority_revision));
    }
    if (p.summary && p.header.band != 0)
        line (words ("Mean in dB; identical participants for PRE and POST. Set changes break lines and fill.",
                    u8"dBで平均。PREとPOSTは同じ打音の組。組が替わる所で線と塗りを切ります。"));
    line (words ("Scroll / Up Down for further facts", u8"スクロール／上下のキーで続き"));
}
}

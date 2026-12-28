#pragma once

#include "HyphaDisplayNumber.h"
#include "HyphaPreSingleDialPreview.h"
#include "HyphaIvoryAltFace.h"
#include "HyphaMetricInstrumentText.h"

namespace hypha::metric_face
{
// An in-memory candidate only. The factory loads both images in an isolated QA runner;
// no env/config/filesystem probing or bundled asset is added to the product.
struct MetricChassisPair
{
    pre_preview::DedicatedSingleChassis pre;
    juce::Image post;
    bool isValid() const noexcept
    {
        return pre.isValid() && post.isValid() && post.getWidth() == pre.image.getWidth()
            && post.getHeight() == pre.image.getHeight();
    }
};

class MeterBackdrop
{
public:
    void paint (juce::Graphics& g, juce::Rectangle<int> chassis, const juce::Image& source)
    {
        const auto scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto unit = juce::jmax (1, juce::roundToInt (chassis.getWidth() * scale / 3.0f));
        if (! raster.isValid() || image != source || raster.getWidth() != unit * 3)
        {
            image = source;
            raster = juce::Image (juce::Image::RGB, unit*3, unit*2, true);
            juce::Graphics layer (raster);
            layer.drawImage (source, raster.getBounds().toFloat(), juce::RectanglePlacement::centred);
            ++builds;
        }
        g.drawImage (raster, chassis.toFloat(), juce::RectanglePlacement::centred);
    }
    unsigned buildsForTest() const noexcept { return builds; }
private:
    juce::Image image, raster;
    unsigned builds = 0;
};

inline int dialCount (observatory::Role role) noexcept { return role == observatory::Role::pre ? 1 : 2; }
inline hybrid_vu::needle_painter::DialGeometry candidateDial (
    juce::Rectangle<int> chassis, const MetricChassisPair& bank, observatory::Role role, int channel)
{
    using namespace hybrid_vu::needle_painter;
    if (role == observatory::Role::pre)
    {
        auto dial = pre_preview::singleDial (chassis);
        dial.pivot = pre_preview::imageHubPivot (chassis, bank.pre);
        return dial;
    }
    auto dial = dialGeometry (faceBounds (chassis), channel);
    // Published two-dial geometry matches the photographed mid hubs in the offscreen reference.
    return dial;
}

inline juce::Point<float> candidatePoint (const hybrid_vu::needle_painter::DialGeometry& dial,
                                          float normalized)
{
    return hybrid_vu::needle_painter::dialPoint (dial, pre_preview::physicalPosition (normalized));
}

inline juce::Point<float> candidateReferenceBandPoint (const hybrid_vu::needle_painter::DialGeometry& dial,
                                                       float normalized)
{
    return dial.pivot + (candidatePoint (dial, normalized) - dial.pivot) * 0.91f;
}

inline juce::Line<float> candidateNeedleLine (const hybrid_vu::needle_painter::DialGeometry& dial,
                                             float normalized, float reach, float capRadius)
{
    const auto ray = (candidatePoint (dial, normalized) - dial.pivot) * reach;
    const auto length = ray.getDistanceFromOrigin();
    const auto inner = length > capRadius ? dial.pivot + ray * (capRadius / length) : dial.pivot + ray;
    return {inner, dial.pivot + ray};
}

inline void drawCandidateText (juce::Graphics& g, const juce::String& text,
    juce::Rectangle<int> box, presentation::Context context, typography::TextRole role,
    juce::Colour colour, text_style::LabelPolicy policy = text_style::LabelPolicy::localized)
{
    constexpr auto instrument = typography::Composition::instrument;
    context = instrumentContext (context);
    g.setFont (labelFont (context, role, instrument));
    g.setColour (colour);
    text_style::draw (g, text, box, context, role, juce::Justification::centred, 1, instrument, policy);
}

inline juce::String endFigure (metric_needle::Face face, bool upper)
{ return (upper ? "+" : "-") + hypha::display_number::fixedAscii (metric_needle::extent (face), face == metric_needle::Face::sharp ? 1 : 0); }

inline juce::Point<int> figureCentre (const hybrid_vu::needle_painter::DialGeometry& dial, juce::Point<float> p)
{ return (dial.pivot + (p - dial.pivot) * 1.22f).toInt(); }

// How far a tick at one end of the scale may reach: short of its own figure, which a small instrument has no
// room to put further out.
inline float endTickLimit (const hybrid_vu::needle_painter::DialGeometry& dial, metric_needle::Face face,
                           bool upper, const presentation::Context& context)
{
    const auto p = candidatePoint (dial, upper ? 1.0f : 0.0f);
    const auto font = instrumentFont (context, typography::TextRole::axis);
    const auto digits = juce::Rectangle<float> (font.getStringWidthFloat (endFigure (face, upper)), font.getHeight() * 0.72f)
        .withCentre (figureCentre (dial, p).toFloat()).expanded (1.5f);
    auto reach = 1.13f;
    while (reach > 1.03f && digits.contains (dial.pivot + (p - dial.pivot) * reach)) reach -= 0.01f;
    return reach;
}

// The ticks at both ends reach equally far, so the wider "+24" does not leave one of them shorter.
inline float endTickReach (const hybrid_vu::needle_painter::DialGeometry& dial, metric_needle::Face face,
                           const presentation::Context& context)
{ return juce::jmin (endTickLimit (dial, face, false, context), endTickLimit (dial, face, true, context)); }

// Equal scale factors are not equal ink lengths when PRE's photographed hub is offset.
inline float prePsrEndReach (const hybrid_vu::needle_painter::DialGeometry& dial,
    bool upper, const presentation::Context& context)
{
    const auto radius = [&] (bool end) {
        return (candidatePoint (dial, end ? 1.0f : 0.0f) - dial.pivot).getDistanceFromOrigin();
    };
    const auto face = metric_needle::Face::psr;
    const auto length = juce::jmin (radius (false) * (endTickLimit (dial, face, false, context) - 1.0f),
                                   radius (true) * (endTickLimit (dial, face, true, context) - 1.0f));
    const auto side = radius (upper);
    return side > 0.0f ? 1.0f + length / side : 1.0f;
}

// 目盛の外の印：弧の先（inner → end の向き）へ出る塗りの矢じり。点だけだと端の値に読める。
inline void paintOffScaleMark (juce::Graphics& g, juce::Point<float> end, juce::Point<float> inner,
                               float length, juce::Colour colour)
{
    const auto along = end - inner;
    const auto distance = along.getDistanceFromOrigin();
    if (! (distance > 0.0f)) return;
    const auto unit = along / distance;
    const auto half = juce::Point<float> (-unit.y, unit.x) * (length * 0.45f);
    juce::Path head;
    head.addTriangle (end + unit * (length * 0.72f), end - unit * (length * 0.28f) + half,
                      end - unit * (length * 0.28f) - half);
    g.setColour (colour);
    g.fillPath (head);
}

inline void paintCandidateDial (juce::Graphics& g, juce::Rectangle<int> chassis,
    const hybrid_vu::needle_painter::DialGeometry& dial, const metric_needle::Frame& frame,
    std::optional<float> needle, double difference, bool isPre, bool ownsReference,
    const metric_needle::Reading& facts, float capRadius, presentation::Context context)
{
    const auto faceWidth = hybrid_vu::needle_painter::faceBounds (chassis).getWidth();
    const auto size = [faceWidth] (float p, float minimum) { return juce::jmax (minimum, faceWidth*p/900.0f); };
    const auto point = [&dial] (float normalized)
    {
        return candidatePoint (dial, normalized);
    };
    if (ownsReference && facts.relativeBand)
    {
        const auto low = *metric_needle::normalized (frame.face, facts.relativeBand->low);
        const auto high = *metric_needle::normalized (frame.face, facts.relativeBand->high);
        juce::Path band;
        band.startNewSubPath (candidateReferenceBandPoint (dial, low));
        for (int step = 1; step <= 32; ++step)
            band.lineTo (candidateReferenceBandPoint (dial, low + (high - low) * static_cast<float> (step) / 32.0f));
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.44f));
        g.strokePath (band, juce::PathStrokeType (size (6.0f, 2.8f)));
    }
    const auto ivory = COL_FLORA_BR.interpolatedWith (COL_NORMAL, 0.34f);
    juce::Path arc; arc.startNewSubPath (point (0.0f));
    for (int step = 1; step <= 60; ++step) arc.lineTo (point (step/60.0f));
    g.setColour (ivory.withAlpha (0.12f)); g.strokePath (arc, juce::PathStrokeType (size (4.5f, 0.8f)));
    g.setColour (ivory); g.strokePath (arc, juce::PathStrokeType (size (2.35f, 0.75f)));
    const auto ready = frame.status == metric_needle::Status::ready && std::isfinite (frame.median);
    const auto endReach = endTickReach (dial, frame.face, context);
    const int groups = frame.face == metric_needle::Face::sharp ? 6 : 8;
    const int sub = chassis.getWidth() <= 300 ? 2 : 3;
    for (int step = 0; step <= groups*sub; ++step)
    {
        const auto t = static_cast<float> (step) / static_cast<float> (groups*sub);
        const auto zero = step*2 == groups*sub, major = step%sub == 0, end = step == 0 || step == groups*sub;
        const auto p = point (t);
        const auto limit = end && isPre && frame.ownIsPre && frame.face == metric_needle::Face::psr
            ? prePsrEndReach (dial, step == groups*sub, context) : endReach;
        const auto reach = zero ? 1.16f : end ? limit : major ? 1.13f : 1.06f;
        g.setColour (zero && ready ? COL_FLORA_BR : ivory.withAlpha (major ? 0.96f : 0.40f));
        g.drawLine ({ p, dial.pivot + (p-dial.pivot)*reach }, size (zero ? 3.6f : major ? 2.6f : 1.2f, major ? 0.9f : 0.5f));
        if (zero || end)
        {
            const auto text = zero ? juce::String ("0") : endFigure (frame.face, step != 0);
            const auto box = juce::Rectangle<int> (juce::roundToInt (size (52.0f, 30.0f)), 16).withCentre (figureCentre (dial, p));
            drawCandidateText (g, text, box, context, typography::TextRole::axis, zero ? COL_FLORA_BR : ivory);
        }
    }
    // 針は端で止まる。端の値と読ませないように、弧の先へ外向きの矢じりを出す（値は数字で出ている）。
    const auto endMark = [&] (double value, juce::Colour colour)
    {
        if (const auto edge = metric_needle::rangeEdge (frame.face, value); edge != 0)
            paintOffScaleMark (g, point (edge < 0 ? 0.0f : 1.0f), point (edge < 0 ? 0.04f : 0.96f),
                               size (15.0f, 8.0f), colour);
    };
    if (ready && needle)
    {
        const auto line = candidateNeedleLine (dial, *needle, 1.11f, capRadius);
        const auto colour = isPre ? COL_SPECTRUM_PRE : COL_FLORA_BR;
        if (frame.face == metric_needle::Face::crest)
            hybrid_vu::needle_painter::paintStroke (g, line, faceWidth, colour);
        else
        {
            g.setColour (colour.withAlpha (0.23f)); g.drawLine (line, size (5.2f, 1.5f));
            g.setColour (colour.brighter (0.15f)); g.drawLine (line, size (2.7f, 0.95f));
        }
        endMark (difference, COL_FLORA_BR);
    }
    // FOLLOW A, measured position and matching definition are checked upstream. Missing REF
    // remains absent; drawing a needle at zero would invent a matched comparison.
    if (ownsReference && facts.referencePosition)
    {
        g.setColour (COL_SPECTRUM_DELTA);
        g.drawLine (candidateNeedleLine (dial, *facts.referencePosition, 1.0f, capRadius), size (2.1f, 1.0f));
        endMark (facts.reference, COL_SPECTRUM_DELTA);
    }
}

inline void paintCandidateWords (juce::Graphics& g, const CandidateWords& words, presentation::Context context)
{
    const auto draw = [&] (const CandidateWord& word, juce::Colour colour) {
        if (word.text.isNotEmpty())
            drawCandidateText (g, word.text, word.box, context, typography::TextRole::legend, colour,
                               text_style::LabelPolicy::fixed);
    };
    draw (words.pre, COL_SPECTRUM_PRE);
    draw (words.reference, COL_SPECTRUM_DELTA);
    draw (words.post, COL_FLORA_BR);
    draw (words.zero, COL_NORMAL);
    // The song at 0 is what the needles are read against: as bright as the zero itself.
    const auto song = COL_NORMAL;
    draw (words.song, song);
    draw (words.notice, words.noticeIsSong ? song : COL_NORMAL);
    draw (words.noticeEnd, COL_NORMAL);
    drawCandidateText (g, words.headline.text, words.headline.box, context, typography::TextRole::legend, COL_NORMAL);
}

inline bool paintIvoryMetric (juce::Graphics& g, juce::Rectangle<int> outer,
                             const hybrid_vu::State& state, const metric_needle::Frame& frame)
{
    if (state.material != meter_material::Material::ivory || outer.isEmpty() || !metric_needle::metric (frame.face))
        return false;
    namespace alt = hybrid_vu::ivory_alt;
    namespace ivory = hybrid_vu::ivory;
    const auto single = state.role == observatory::Role::pre;
    const auto context = state.presentation;
    const auto line = static_cast<float> (instrumentLine (context));
    const auto layout = alt::layout (outer, state.role, line);
    hybrid_vu::paintVuStatic (g, outer, state);
    const auto name = juce::String (metric_needle::label (frame.face));
    const auto precise = frame.face == metric_needle::Face::sharp;
    const std::array<double, 4> fractions { -0.5, -0.25, 0.25, 0.5 };
    std::array<std::pair<float, juce::String>, 7> numbers {{
        { 0.5f, "0" }, { 0.0f, endFigure (frame.face, false) }, { 1.0f, endFigure (frame.face, true) }
    }};
    if (outer.getWidth() >= 600)
        for (size_t i = 0; i < fractions.size(); ++i)
        {
            const auto n = metric_needle::extent (frame.face) * fractions[i];
            numbers[i + 3] = { static_cast<float> (0.5 + 0.5 * fractions[i]),
                (n > 0.0 ? "+" : "") + (precise ? hypha::display_number::fixedAscii (n, 2) : juce::String (static_cast<int> (n))) };
        }
    for (int slot = 0; slot < layout.count; ++slot)
    {
        const auto plate = layout.plates[static_cast<size_t> (slot)];
        alt::paintBody (g, plate);
        alt::paintTicks (g, plate, 0.5f, numbers, context);
    }
    hybrid_vu::paintVuDynamic (g, outer, state);
    const auto facts = metric_needle::reading (frame);
    for (int slot = 0; slot < layout.count; ++slot)
    {
        const auto plate = layout.plates[static_cast<size_t> (slot)];
        const auto own = single || slot == 1;
        const auto value = own ? facts.own : facts.pre;
        const auto needle = own ? facts.ownPosition : facts.prePosition;
        if (own && facts.relativeBand && (!single || frame.face == metric_needle::Face::psr
                                                   || frame.face == metric_needle::Face::crest))
        {
            const auto lo = metric_needle::normalized (frame.face, facts.relativeBand->low);
            const auto hi = metric_needle::normalized (frame.face, facts.relativeBand->high);
            if (lo && hi) alt::paintBand (g, plate, *lo, *hi);
        }
        if (!single && own && facts.referencePosition)
            alt::paintCompanion (g, plate, *facts.referencePosition, juce::Colour (alt::companionRef));
        if (needle)
        {
            if (own) ivory::paintNeedle (g, plate, *needle, true);
            else alt::paintCompanion (g, plate, *needle, juce::Colour (alt::companionPre));
        }
        alt::paintTop (g, plate);
        const auto markLimit = [&] (double reading, juce::Colour colour) {
            const auto edge = metric_needle::rangeEdge (frame.face, reading);
            if (edge != 0)
            {
                paintOffScaleMark (g, plate.map (ivory::radial (edge < 0 ? -44.0f : 44.0f, 148.0f)),
                                   plate.map (ivory::radial (edge < 0 ? -41.0f : 41.0f, 148.0f)), 9.0f, colour);
            }
        };
        markLimit (value, juce::Colour (ivory::ink));
        if (!single && own && facts.referencePosition) markLimit (facts.reference, juce::Colour (alt::companionRef));
        alt::dialCaption (g, plate, context, name, { 150.0f, 127.0f }, 26.0f);
        if (!alt::isSmall (outer))
            alt::dialCaption (g, plate, context, single || slot == 0 ? "PRE" : "POST", { 43.0f, 153.0f }, 14.0f, false, true);
    }
    const auto oldWords = candidateWords (pre_preview::chassisBounds (outer), frame, facts, single, context);
    const auto draw = [&] (const juce::String& text, juce::Rectangle<int> box, juce::Colour colour, bool songName = false) {
        if (text.isEmpty() || box.getWidth() <= 2 || box.isEmpty()) return;
        const auto font = instrumentFont (context);
        const auto textFont = songName ? alt::songNameFont (font, text) : alt::noticeFont (font, text);
        const auto shown = text_style::ellipsizedKeepingVersion (text, textFont, static_cast<float> (box.getWidth() - 2));
        g.setColour (colour);
        text_style::drawMeasured (g, shown, box, textFont, juce::Justification::centred);
    };
    const auto darkPre = COL_NORMAL;
    const auto refColour = COL_SPECTRUM_DELTA;
    auto footer = layout.footer.toNearestInt();
    const bool narrowFace = alt::isSmall (outer);
    const bool ready = candidateReady (frame);
    const auto song = displayableText (juce::String::fromUTF8 (frame.song.c_str()));
    const auto unit = juce::String (metric_needle::unit (frame.face));
    const auto zero = ready ? alt::metricZeroLabel (name, hypha::display_number::fixedAscii (frame.median, 2), unit) : oldWords.headline.text;
    const auto notice = oldWords.notice.text + (oldWords.noticeEnd.text.isNotEmpty() ? " " + oldWords.noticeEnd.text : "");
    const auto font = instrumentFont (context);
    const auto valueFont = [&] (const juce::String& value) {
        return alt::noticeFont (font, value);
    };
    const auto liveText = [&] (const char* side, double value, const juce::String& ordinary, juce::Rectangle<int> cell) {
        const auto chosen = liveValueText (frame, side, value, ordinary, font, static_cast<float> (cell.getWidth()));
        return valueFont (chosen).getStringWidthFloat (chosen) + 3.0f <= cell.getWidth() ? chosen : ordinary;
    };
    const auto preText = "PRE " + candidateSignedNumber (single ? facts.readoutOwn : facts.readoutPre);
    const auto postText = "POST " + candidateSignedNumber (facts.readoutOwn);
    const auto refText = oldWords.reference.text;
    const bool psrStatus = !ready && frame.face == metric_needle::Face::psr;
    const auto status = psrStatus ? text_style::shownText (oldWords.headline.text) : juce::String();
    const auto detail = oldWords.noticeIsSong ? song : notice;
    if (single && !narrowFace)
    {
        const auto left = layout.sideLeft.toNearestInt(), right = layout.sideRight.toNearestInt();
        const auto refCell = left.withSizeKeepingCentre (left.getWidth(), juce::roundToInt (line));
        const auto value = right.withSizeKeepingCentre (right.getWidth(), juce::roundToInt (line));
        const auto zeroInCell = ready && frame.face == metric_needle::Face::psr &&
            font.getStringWidthFloat (zero) + 2.0f > refCell.getWidth()
            ? juce::String ("0 = ") + hypha::display_number::fixedAscii (frame.median, 2) + " " + unit : zero;
        if (psrStatus)
        {
            draw (status, refCell.translated (0, -juce::roundToInt (line)), COL_NORMAL);
            draw (detail, refCell, COL_NORMAL, oldWords.noticeIsSong);
        }
        else
            draw (ready ? zeroInCell : notice, refCell, COL_NORMAL);
        if (ready && song.isNotEmpty()) draw (("0 = " + song), refCell.translated (0, -juce::roundToInt (line)), COL_NORMAL, true);
        if (ready) draw (liveText ("PRE", facts.readoutOwn, preText + " " + unit, value), value, darkPre);
    }
    else if (ready)
    {
        const auto widthOf = [&] (const juce::String& text, bool songName = false) {
            const auto width = songName ? alt::songNameFont (font, text).getStringWidthFloat (text)
                : valueFont (text).getStringWidthFloat (text);
            return static_cast<int> (std::ceil (width)) + 6; };
        if (!single && !narrowFace)
        {
            const auto withUnit = [&unit] (const juce::String& value) { return value.isEmpty() ? value : value + " " + unit; };
            const auto pre = withUnit (preText), post = withUnit (postText), ref = withUnit (refText);
            // Use the same cells before, during and after a wait. Only reserve the
            // longer words on sizes with room; smaller values keep their usual text.
            const auto liveWidth = [&] (const char* side, double live, const juce::String& ordinary) {
                if (frame.face != metric_needle::Face::psr || outer.getWidth() < 600 || std::isfinite (live))
                    return widthOf (ordinary);
                const auto waiting = juce::String (side) + " " + text_style::shownText ("PREPARING");
                return juce::jmax (widthOf (ordinary),
                    static_cast<int> (std::ceil (valueFont (waiting).getStringWidthFloat (waiting))) + 6);
            };
            const auto postWidth = liveWidth ("POST", facts.readoutOwn, post);
            const auto left = alt::footerCell (layout.footer, layout.plates[0],
                static_cast<float> (liveWidth ("PRE", facts.readoutPre, pre))).toNearestInt();
            const auto right = alt::footerCell (layout.footer, layout.plates[1],
                static_cast<float> (postWidth + widthOf (ref))).toNearestInt();
            auto headline = footer.withRight (left.getX() - 4);
            const auto namedZero = zero + "  " + song;
            const bool psrNameFits = frame.face != metric_needle::Face::psr || song.isEmpty()
                || widthOf (namedZero, true) <= headline.getWidth();
            if (! left.isEmpty() && ! right.isEmpty() && left.getRight() + 4 <= right.getX()
                && widthOf (zero) <= headline.getWidth() && psrNameFits)
            {
                const auto showSong = song.isNotEmpty() && widthOf (namedZero, true) <= headline.getWidth();
                const auto title = showSong ? namedZero : zero;
                draw (title, headline.removeFromLeft (widthOf (title, showSong)), COL_NORMAL, showSong);
                const auto postCell = right.withWidth (postWidth);
                draw (liveText ("PRE", facts.readoutPre, pre, left), left, darkPre);
                draw (liveText ("POST", facts.readoutOwn, post, postCell), postCell, COL_FLORA_BR);
                draw (ref, right.withTrimmedLeft (postWidth), refColour);
                hybrid_vu::paintIvoryPeakLabels (g, outer, state);
                return true;
            }
        }
        // Keep the measure + zero reference + unit readable; song is the only optional part.
        const auto needed = widthOf (preText) + (!single ? widthOf (postText) + widthOf (refText) : 0);
        const auto namedZero = zero + "  " + song;
        const auto fits = footer.getWidth() - needed;
        const auto caption = frame.face == metric_needle::Face::psr && song.isNotEmpty() && fits > widthOf (zero)
            ? text_style::ellipsizedKeepingVersion (namedZero, alt::songNameFont (font, namedZero), static_cast<float> (fits - 6))
            : namedZero;
        const auto showSong = (!narrowFace || frame.face == metric_needle::Face::psr) &&
            song.isNotEmpty() && (caption == namedZero || (caption.startsWith (zero + "  ") && caption.length() > zero.length() + 3))
            && widthOf (caption, true) <= fits;
        const auto visibleZero = showSong ? caption : zero;
        draw (visibleZero, footer.removeFromLeft (juce::jmin (widthOf (visibleZero, showSong), footer.getWidth())), COL_NORMAL, showSong);
        const auto preCell = footer.removeFromLeft (juce::jmin (widthOf (preText), footer.getWidth()));
        draw (liveText ("PRE", single ? facts.readoutOwn : facts.readoutPre, preText, preCell), preCell, darkPre);
        if (!single)
        {
            const auto postCell = footer.removeFromLeft (juce::jmin (widthOf (postText), footer.getWidth()));
            draw (liveText ("POST", facts.readoutOwn, postText, postCell), postCell, COL_FLORA_BR);
            draw (refText, footer, refColour);
        }
    }
    else if (psrStatus)
    {
        const auto rawWidth = juce::roundToInt (std::ceil (valueFont (status).getStringWidthFloat (status))) + 8;
        const auto heading = footer.removeFromLeft (juce::jmin (rawWidth, footer.getWidth()));
        draw (status, heading, COL_NORMAL);
        draw (detail, footer, COL_NORMAL, oldWords.noticeIsSong);
    }
    else
        draw (zero + (notice.isNotEmpty() ? "  " + notice : ""), footer, COL_NORMAL);
    hybrid_vu::paintIvoryPeakLabels (g, outer, state);
    return true;
}

inline bool paintMetricCandidate (juce::Graphics& g, juce::Rectangle<int> outer,
    const hybrid_vu::State& state, const metric_needle::Frame& frame,
    const MetricChassisPair* mid, MeterBackdrop& backdrop)
{
    if (state.material == meter_material::Material::ivory)
        return paintIvoryMetric (g, outer, state, frame);
    if (mid == nullptr || ! mid->isValid() || ! metric_needle::metric (frame.face))
        return false; // not chosen yet: do not draw or change the existing VU/old PRE or POST.
    const auto chassis = pre_preview::chassisBounds (outer);
    if (chassis.isEmpty()) return false;
    const bool one = dialCount (state.role) == 1;
    backdrop.paint (g, chassis, one ? mid->pre.image : mid->post);
    hybrid_vu::paintDynamic (g, chassis, state);
    const auto facts = metric_needle::reading (frame);
    const auto context = state.presentation;
    for (int slot = 0; slot < dialCount (state.role); ++slot)
    {
        const auto dial = candidateDial (chassis, *mid, state.role, slot);
        const bool isPre = one || slot == 0;
        const bool own = one || slot == 1;
        const auto cap = (one ? mid->pre.frontCapRadius3072 : 57.0f) * chassis.getWidth()/3072.0f + 1.5f;
        paintCandidateDial (g, chassis, dial, frame, own ? facts.ownPosition : facts.prePosition,
                            own ? facts.own : facts.pre, isPre, own, facts, cap, context);
    }
    paintCandidateWords (g, candidateWords (chassis, frame, facts, one, context), context);
    return true;
}
}

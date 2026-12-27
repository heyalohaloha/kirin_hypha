#include "HyphaDisplayDecimal.h"
#include "HyphaDisplayNumber.h"
#include "HyphaSpacePainter.h"
#include "HyphaPlayFirstHint.h"
#include "HyphaSpaceAppearance.h"
#include "HyphaSpaceNoInput.h"
#include "HyphaSpaceScales.h"

#include "HyphaMonoSumPainter.h"
#include "HyphaSpacePresentationGuard.h"
#include "HyphaObservatoryContract.h"

#include "HyphaTheme.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"

#include <cmath>
#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace hypha::space_field
{
namespace
{
struct Layout
{
    juce::Rectangle<int> title, field, plot, balance, correlation, mono;
    bool glance = false;
};

Layout layoutFor (juce::Rectangle<int> area, bool compact, presentation::Context presentation)
{
    Layout result;
    result.glance = compact && presentation.density == observatory::Density::compact;
    if (result.glance)
    {
        area.reduce (6, 4);
        const int column = juce::jlimit (56, 96, (area.getWidth() - area.getHeight()) / 2);
        result.balance = area.removeFromLeft (column);
        result.correlation = area.removeFromRight (column);
        const int side = juce::jmin (area.getWidth(), area.getHeight());
        result.field = juce::Rectangle<int> (0, 0, side, side).withCentre (area.getCentre())
                           .reduced (main_frame::inset());
        result.plot = result.field.reduced (8);
        return result;
    }
    area.reduce (compact ? 6 : 9, compact ? 5 : 7);
    result.title = area.withHeight (compact ? 14 : 18); // 状態の語がある時だけ図の上の角に重ねる
    const int gap = compact ? 5 : 8;
    // MONO is added only where it costs nothing that SPACE already shows. The scatter answers
    // "wide or narrow" at a glance and stays the panel's own picture; MONO is a chart to read,
    // and it is worth having only once there is room for both to be themselves.
    //
    // With MONO the square keeps the panel's full height on the left, and BAL and CORR side by
    // side, then MONO under them, share the column on its right. MONO used to run under the whole
    // row, which cut the square to half the height and left wide empty sides at 300%. The column
    // has to hold MONO's plot and both boxes beside a full-height square,
    // measured from the panel rather than a size preset: today only the largest editor has it.
    constexpr int monoStripMinimum = 116;
    constexpr int monoColumnMinimum = 360;
    const int fieldInset = compact ? 11 : 16;
    const int metricsHeight = juce::jlimit (96, 150, area.getHeight() / 4);
    const bool showMono = ! compact
                       && area.getWidth() - area.getHeight() - gap >= monoColumnMinimum
                       && area.getHeight() - metricsHeight - gap >= monoStripMinimum;
    auto& field = result.field; auto& mono = result.mono;
    auto& balance = result.balance; auto& correlationBox = result.correlation;
    if (showMono)
    {
        field = area.removeFromLeft (area.getHeight());
        area.removeFromLeft (gap);
        auto metrics = area.removeFromTop (metricsHeight);
        area.removeFromTop (gap);
        mono = area;
        balance = metrics.removeFromLeft ((metrics.getWidth() - gap) / 2);
        metrics.removeFromLeft (gap);
        correlationBox = metrics;
    }
    else
    {
        // A square or portrait export has height instead of a spare right
        // column. Keep the original scatter and metric sizes on the editor.
        if (presentation.output == presentation::OutputTarget::capture && ! compact
            && area.getWidth() >= monoColumnMinimum
            && area.getHeight() >= monoStripMinimum + 2 * (metricsHeight + gap))
        {
            mono = area.removeFromBottom (juce::jmax (monoStripMinimum, area.getHeight() / 3));
            area.removeFromBottom (gap);
        }
        const int metricWidth = juce::jlimit (82, compact ? 102 : 168,
                                              juce::roundToInt (area.getWidth() * 0.31f));
        auto metrics = area.removeFromRight (metricWidth);
        area.removeFromRight (gap);
        const int side = juce::jmin (area.getWidth(), area.getHeight());
        field = juce::Rectangle<int> (0, 0, side, side).withCentre (area.getCentre());
        balance = metrics.removeFromTop ((metrics.getHeight() - gap) / 2);
        metrics.removeFromTop (gap);
        correlationBox = metrics;
    }
    field.reduce (main_frame::inset(), main_frame::inset()); // the page's main window, in its frame
    result.plot = field.reduced (fieldInset);
    return result;
}

void drawPanel (juce::Graphics& g, juce::Rectangle<int> area,
                bool compact, float radius = 4.0f)
{
    surface_material::paintPanel (g, area.toFloat(), compact ? 0.96f : 0.76f, radius);
}

juce::String balanceText (const KirinMeterSession& meter, bool available)
{
    if (! available)
        return "---";
    if (meter.balance_state == KIRIN_BALANCE_LEFT_ONLY)
        return "L ONLY";
    if (meter.balance_state == KIRIN_BALANCE_RIGHT_ONLY)
        return "R ONLY";
    if (meter.balance_state != KIRIN_BALANCE_NUMERIC || ! std::isfinite (meter.balance_db))
        return "---";
    // 正は左が大きい（10 log10 (L / R)）。符号ではなく寄っている側で言う。
    const auto rounded = display_decimal::rounded (meter.balance_db, 1);
    const auto amount = hypha::display_number::fixedAscii (std::abs (rounded), 1);
    return rounded > 0.0 ? "L " + amount : rounded < 0.0 ? "R " + amount : amount;
}

// 数字（またはその前の字）がある値だけに単位 dB を付ける。
bool hasDecibels (const juce::String& value) { return value.containsAnyOf ("0123456789"); }

struct Scale { float position; bool known; const char* left; const char* right; };

void drawMetric (juce::Graphics& g,
                 juce::Rectangle<int> area,
                 const char* label,
                 const juce::String& value,
                 Scale scale,
                 const char* unit,
                 bool compact,
                 presentation::Context presentation)
{
    drawPanel (g, area, compact);
    area.reduce (compact ? 5 : 9, compact ? 3 : 7);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::metricLabel,
                          typography::Composition::visualization));
    text_style::drawText (g, label, area.removeFromTop (compact ? 10 : 16),
                juce::Justification::centredLeft);
    const auto scaleArea = area.removeFromBottom (juce::jlimit (10, 28, area.getHeight() / 3));
    g.setColour (value == "---" ? COL_MUTED : COL_NORMAL);
    auto face = monoFont (presentation, typography::TextRole::primaryValue,
                          typography::Composition::visualization);
    const auto larger = labelFont (face, juce::jmin ((float) area.getHeight() * 0.9f, face.getHeight() * 1.6f));
    const auto unitFont = labelFont (presentation, typography::TextRole::unit,
                                     typography::Composition::visualization);
    const float unitWidth = unit != nullptr ? text_style::shownWidth (unitFont, unit) + 4.0f : 0.0f;
    const float room = (float) area.getWidth() - unitWidth;
    if (larger.getHeight() > face.getHeight() && tabularTextWidth (larger, value) <= room)
        face = larger;
    const float width = juce::jmin (room, tabularTextWidth (face, value) + 1.0f);
    auto line = area.toFloat().withSizeKeepingCentre (width + unitWidth, (float) area.getHeight());
    drawTabularText (g, face, value, line.removeFromLeft (width), juce::Justification::centred);
    if (unit != nullptr)
    {
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (labelFont (unitFont, unitFont.getHeight()));
        const auto baseline = line.getCentreY() + face.getHeight() * 0.5f - face.getDescent();
        text_style::drawText (g, unit, juce::Rectangle<float> (line.getX() + 4.0f, baseline - unitFont.getAscent(),
                                  unitWidth, unitFont.getHeight()).toNearestInt(), juce::Justification::centredLeft);
    }
    space_scales::paint (g, scaleArea.toFloat(), scale.position, scale.known, scale.left, scale.right,
                         labelFont (presentation, typography::TextRole::unit,
                                    typography::Composition::visualization));
}

void drawFieldAxes (juce::Graphics& g, juce::Rectangle<float> plot, presentation::Context presentation)
{
    const auto centre = plot.getCentre();
    g.setColour (COL_MUTED.withAlpha (0.18f));
    g.drawLine (centre.x, plot.getY(), centre.x, plot.getBottom(), 0.7f);
    g.drawLine (plot.getX(), centre.y, plot.getRight(), centre.y, 0.7f);

    juce::Path physicalBounds;
    physicalBounds.startNewSubPath (centre.x, plot.getY());
    physicalBounds.lineTo (plot.getRight(), centre.y);
    physicalBounds.lineTo (centre.x, plot.getBottom());
    physicalBounds.lineTo (plot.getX(), centre.y);
    physicalBounds.closeSubPath();
    g.setColour (COL_FLORA.withAlpha (space_appearance::physicalOutlineOpacity));
    g.strokePath (physicalBounds, juce::PathStrokeType (0.8f));

    if (plot.getWidth() < 130.0f) return;
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (monoFont (presentation, typography::TextRole::axis, typography::Composition::visualization));
    const auto mark = [&] (const char* text, float x, float y)
    {
        text_style::drawText (g, text, juce::Rectangle<float> (x - 8.0f, y - 7.0f, 16.0f, 14.0f).toNearestInt(),
                              juce::Justification::centred);
    };
    const float quarter = plot.getWidth() * 0.25f, lift = 9.0f;
    mark ("L", centre.x - quarter - lift, centre.y - quarter - lift);
    mark ("R", centre.x + quarter + lift, centre.y - quarter - lift);
}

void drawDensity (juce::Graphics& g,
                  juce::Rectangle<float> plot,
                  const KirinMeterSession& meter)
{
    if (plot.isEmpty()) return;
    static constexpr int bins = static_cast<int> (KIRIN_STEREO_FIELD_SIZE);
    constexpr int side = (bins - 1) * 6 + 1;
    juce::Image densityField (juce::Image::ARGB, side, side, true);
    if (! densityField.isValid()) return;
    {
        juce::Image::BitmapData pixels (densityField, juce::Image::BitmapData::writeOnly);
        const auto at = [&meter] (int x, int y)
        {
            const int column = space_appearance::sideSign < 0.0f ? bins - 1 - x : x;
            return (float) meter.field_density[static_cast<size_t> (y * bins + column)] / 255.0f;
        };
        const auto ease = [] (float t) { return t * t * (3.0f - 2.0f * t); };
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                const int x0 = juce::jmin (bins - 2, x / 6), y0 = juce::jmin (bins - 2, y / 6);
                const float fx = ease ((float) (x - x0 * 6) / 6.0f), fy = ease ((float) (y - y0 * 6) / 6.0f);
                const float strength = (at (x0, y0) * (1 - fx) + at (x0 + 1, y0) * fx) * (1 - fy)
                                     + (at (x0, y0 + 1) * (1 - fx) + at (x0 + 1, y0 + 1) * fx) * fy;
                const auto colour = COL_SPECTRUM_POST.interpolatedWith (COL_FLORA_BR, strength * 0.40f);
                pixels.setPixelColour (x, y, strength <= 0.0f ? juce::Colours::transparentBlack
                                       : colour.withAlpha (juce::jmin (1.0f, strength * 6.0f) * (0.08f + strength * 0.78f)));
            }
    }
    // Only the visual interpolation changes; the original bin data and stereo axes are intact.
    juce::Graphics::ScopedSaveState saved (g);
    g.setOpacity (space_appearance::densityImageOpacity);
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
    g.drawImage (densityField, plot, juce::RectanglePlacement::stretchToFit, false);
}

// A bare number beside the 100% scatter: its label above, the value in the largest of the
// metric faces that fits the column, no panel.
void drawBareMetric (juce::Graphics& g, juce::Rectangle<int> column, const char* label,
                     const juce::String& value, const char* unit, presentation::Context presentation)
{
    const auto captionFont = labelFont (presentation, typography::TextRole::metricLabel,
                                        typography::Composition::visualization);
    auto valueFont = monoFont (presentation, typography::TextRole::primaryValue,
                               typography::Composition::facts);
    for (const auto composition : { typography::Composition::instrument,
                                    typography::Composition::visualization })
        if (tabularTextWidth (valueFont, value) > (float) column.getWidth())
            valueFont = monoFont (presentation, typography::TextRole::primaryValue, composition);
    const auto labelHeight = juce::roundToInt (captionFont.getHeight());
    const auto valueHeight = juce::roundToInt (valueFont.getHeight()) + 2;
    const int unitHeight = unit != nullptr ? labelHeight : 0;
    auto cell = column.withSizeKeepingCentre (column.getWidth(), labelHeight + valueHeight + unitHeight);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::metricLabel,
                          typography::Composition::visualization));
    text_style::drawText (g, label, cell.removeFromTop (labelHeight), juce::Justification::centred);
    g.setColour (value == "---" ? COL_MUTED : COL_NORMAL);
    drawTabularText (g, valueFont, value, cell.removeFromTop (valueHeight).toFloat(), juce::Justification::centred);
    if (unit == nullptr) return;
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (labelFont (captionFont, captionFont.getHeight()));
    text_style::drawText (g, unit, cell, juce::Justification::centred);
}

// 100% is read at a glance: the scatter takes the whole height, BAL stands on its left and CORR
// on its right as bare numbers. The title row goes; a field still warming states its count in the
// corner, and a field that cannot be drawn states why in its centre.
void paintGlance (juce::Graphics& g, const Layout& placement, const KirinMeterSession& meter,
                  bool available, bool fieldAvailable, const juce::String& state,
                  presentation::Context presentation, space_live::Display* live)
{
    const auto& field = placement.field;
    const auto& balance = placement.balance;
    const auto& correlation = placement.correlation;
    drawPanel (g, field, true);
    main_frame::paint (g, field.toFloat());
    const auto plot = placement.plot.toFloat();
    drawFieldAxes (g, plot, presentation);
    if (live) live->paint (g, plot);
    else if (fieldAvailable) drawDensity (g, plot, meter);
    if (! available && ! live)
        play_first::space (g, field.reduced (5, 3), presentation);
    else if ((! live && state != "30/30") || (available && meter.channels == 1))
    {
        g.setColour (fieldAvailable ? COL_SPECTRUM_POST : COL_TEXT_SECONDARY);
        g.setFont (monoFont (presentation, typography::TextRole::legend,
                             typography::Composition::visualization));
        text_style::drawText (g, state, field.reduced (5, 3),
                    fieldAvailable ? juce::Justification::topLeft : juce::Justification::centred);
    }
    space_no_input::paint (g, field.reduced (5, 3), meter, available, live, presentation);
    const bool stereoMetrics = space_guard::showStereoMetrics (meter.channels, available);
    const auto balanceValue = balanceText (meter, stereoMetrics);
    drawBareMetric (g, balance, "BAL", balanceValue, hasDecibels (balanceValue) ? "dB" : nullptr, presentation);
    drawBareMetric (g, correlation, "CORR",
                    stereoMetrics && std::isfinite (meter.correlation)
                        ? hypha::display_number::fixedAscii (display_decimal::rounded (meter.correlation, 2), 2) : "---",
                    nullptr, presentation);
}
}

juce::Rectangle<int> plotBounds (juce::Rectangle<int> area, bool compact, presentation::Context context)
{
    return layoutFor (area, compact, context).plot;
}

void paint (juce::Graphics& g,
            juce::Rectangle<int> area,
            const KirinMeterSession& meter,
            const mono_sum_history::History& monoHistory,
            bool available,
            bool haveFormat,
            bool compactMeter,
            presentation::Context presentation, space_live::Display* live)
{
    const bool compact = compactMeter;
    // Landscape has 193 logical pixels under the fixed capture header.
    // Give just the saved panel 1.5 output pixels per unit instead of two,
    // so the same curve, history and metric boxes fit without clipping.
    juce::Graphics::ScopedSaveState saved (g);
    if (presentation.output == presentation::OutputTarget::capture && ! compact
        && area.getWidth() > area.getHeight() * 2
        && layoutFor (area, compact, presentation).mono.isEmpty())
    {
        constexpr float scale = 1.5f / observatory::captureRenderScale;
        g.addTransform (juce::AffineTransform::scale (scale).translated (
            (float) area.getX(), (float) area.getY()));
        area = { 0, 0, (int) ((float) area.getWidth() / scale), (int) ((float) area.getHeight() / scale) };
    }
    drawPanel (g, area, compact);
    const auto placement = layoutFor (area, compact, presentation);
    const bool glance = placement.glance;
    const auto title = placement.title;
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (monoFont (presentation, typography::TextRole::legend,
                         typography::Composition::visualization));
    // The live tap and meter arrive separately. A format switch must not show a stale
    // stereo trace beside confirmed mono. Unknown layout can still warm from a valid tap.
    if (! space_guard::showLiveTrace (meter.channels, haveFormat)) live = nullptr;
    const bool fieldAvailable = available && meter.channels == 2
                             && meter.field_size == KIRIN_STEREO_FIELD_SIZE
                             && meter.field_observation_count > 0u;
    // A known surround or unknown layout is not mono. Never show 30/30 for an invalid field.
    const auto fieldState = ! available ? juce::String ("No stereo field measured")
                          : meter.channels == 1 ? juce::String ("MONO INPUT")
                          : meter.channels != 2 ? juce::String ("Stereo input required")
                          : meter.field_size != KIRIN_STEREO_FIELD_SIZE ? juce::String ("No stereo field measured")
                          : meter.field_observation_count < 30u
                              ? "WARMING " + juce::String (meter.field_observation_count) + "/30"
                              : juce::String ("30/30");
    const auto compactFieldState = ! available ? juce::String ("Field unmeasured")
                                 : meter.channels == 1 ? juce::String ("MONO")
                                 : meter.channels != 2 ? juce::String ("Stereo input only")
                                 : meter.field_size != KIRIN_STEREO_FIELD_SIZE ? juce::String ("Field unmeasured")
                                 : meter.field_observation_count < 30u
                                     ? juce::String (meter.field_observation_count) + "/30"
                                     : juce::String ("30/30");
    if (glance)
    {
        paintGlance (g, placement, meter, available, fieldAvailable, compactFieldState, presentation, live);
        return;
    }
    const auto& field = placement.field;
    const auto& mono = placement.mono;
    const auto& balance = placement.balance;
    const auto& correlationBox = placement.correlation;
    drawPanel (g, field, compact);
    main_frame::paint (g, field.toFloat());
    const auto plot = placement.plot.toFloat();
    drawFieldAxes (g, plot, presentation);
    if (live) live->paint (g, plot);
    else if (fieldAvailable) drawDensity (g, plot, meter);
    if (! available && ! live)
        play_first::space (g, plot.getSmallestIntegerContainer(), presentation);
    else if (! fieldAvailable && ! compact && ! live)
    {
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (monoFont (presentation, typography::TextRole::status,
                             typography::Composition::visualization));
        // A narrow field takes the short wording instead of squeezing the long one (5.1 in Japanese).
        const auto room = plot.getSmallestIntegerContainer();
        const auto fits = text_style::shownWidth (g.getCurrentFont(), fieldState) <= (float) room.getWidth();
        text_style::drawText (g, fits ? fieldState : compactFieldState, room, juce::Justification::centred);
    }
    space_no_input::paint (g, plot.getSmallestIntegerContainer(), meter, available, live, presentation);
    // 窓の長さと「30/30」は足元の説明で足りる。準備中と mono の知らせだけを図の角に出す。
    const auto titleState = compact ? compactFieldState : fieldState;
    if ((compact || fieldAvailable || live) && (! live || meter.channels == 1) && titleState != "30/30")
    {
        g.setColour (fieldAvailable ? COL_SPECTRUM_POST : COL_MUTED);
        g.setFont (monoFont (presentation, typography::TextRole::legend, typography::Composition::visualization));
        text_style::drawText (g, titleState, title.withWidth (field.getRight() - title.getX()).reduced (6, 2),
                              juce::Justification::centredRight);
    }
    if (! mono.isEmpty())
    {
        drawPanel (g, mono, compact);
        mono_sum_curve::paint (g, mono.reduced (4, 3), meter, monoHistory, available, false,
                               true, presentation);
    }

    const bool stereoMetrics = space_guard::showStereoMetrics (meter.channels, available);
    // 正の BAL は L が大きい。印は大きい側へ寄る（左が L）。片側だけの時は端に置く。
    const bool leftOnly = meter.balance_state == KIRIN_BALANCE_LEFT_ONLY;
    const bool rightOnly = meter.balance_state == KIRIN_BALANCE_RIGHT_ONLY;
    const bool numeric = meter.balance_state == KIRIN_BALANCE_NUMERIC && std::isfinite (meter.balance_db);
    const float balanceAt = leftOnly ? 0.0f : rightOnly ? 1.0f : numeric
        ? 0.5f - (float) meter.balance_db / (2.0f * space_scales::balanceRangeDb) : 0.5f;
    const auto balanceValue = balanceText (meter, stereoMetrics);
    drawMetric (g, balance, compact ? "BAL" : "L/R BALANCE", balanceValue,
                { balanceAt, stereoMetrics && (leftOnly || rightOnly || numeric), "L", "R" },
                hasDecibels (balanceValue) ? "dB" : nullptr, compact, presentation);
    const auto correlation = stereoMetrics && std::isfinite (meter.correlation)
        ? hypha::display_number::fixedAscii (display_decimal::rounded (meter.correlation, 2), 2) : "---";
    const bool correlated = stereoMetrics && std::isfinite (meter.correlation);
    drawMetric (g, correlationBox, compact ? "CORR" : "CORRELATION", correlation,
                { correlated ? 0.5f + 0.5f * (float) meter.correlation : 0.5f, correlated, u8"−1", "+1" },
                nullptr, compact, presentation);
}
}

namespace hypha::space_live
{
bool Display::nativeShowing (const juce::ComponentPeer& peer)
{
   #if JUCE_MAC
    // Plug-in peers are NSViews. A host can conceal their native ancestors without
    // changing any JUCE Component flags; only the message thread queries AppKit.
    const auto view = static_cast<id> (peer.getNativeHandle());
    if (view == nullptr) return false;
    const auto object = reinterpret_cast<id (*) (id, SEL)> (objc_msgSend);
    const auto flag = reinterpret_cast<BOOL (*) (id, SEL)> (objc_msgSend);
    const auto window = object (view, sel_registerName ("window"));
    return window != nullptr && flag (window, sel_registerName ("isVisible"))
        && ! flag (window, sel_registerName ("isMiniaturized"))
        && ! flag (view, sel_registerName ("isHiddenOrHasHiddenAncestor"));
   #elif JUCE_WINDOWS
    // An embedded peer's own flags do not reflect a hidden or minimised native host parent.
    auto window = static_cast<HWND> (peer.getNativeHandle());
    if (window == nullptr || ! IsWindowVisible (window)) return false;
    for (; window != nullptr; window = GetAncestor (window, GA_PARENT))
        if (IsIconic (window)) return false;
   #else
    juce::ignoreUnused (peer);
   #endif
    return true;
}
void Display::buildRaster (int pixels)
{
    if (! raster.isValid() || raster.getWidth() != pixels)
        raster = juce::Image (juce::Image::ARGB, pixels, pixels, false);
    else
        raster.duplicateIfShared(); // protect any copy held by a rendering backend
    if (! raster.isValid()) return; // No BitmapData can be mapped; leave the accepted samples intact.
    auto& ink = buffers.ink;
    ink.assign (static_cast<std::size_t> (pixels * pixels), 0.0f);
    for (std::size_t i = 0; i < snapshot.samples.size(); ++i)
    {
        const auto s = snapshot.samples[i];
        if (! std::isfinite (s.left) || ! std::isfinite (s.right)
            || std::abs (s.left) + std::abs (s.right) < 1.0e-12f) continue;
        // 向きと形はそのまま、全体を同じ倍率で大きくする。枠を越える点は向きを保って縁に置く。
        const float side = (s.left - s.right) * 0.5f * scale.zoom, mid = (s.left + s.right) * 0.5f * scale.zoom;
        const float reach = std::abs (side) + std::abs (mid);
        const float inside = reach > 1.0f ? 1.0f / reach : 1.0f;
        const float x = (space_appearance::sideSign * side * inside + 1.0f) * 0.5f * (float) (pixels - 2);
        const float y = (1.0f - mid * inside) * 0.5f * (float) (pixels - 2);
        const int ix = juce::jlimit (0, pixels - 2, static_cast<int> (x)), iy = juce::jlimit (0, pixels - 2, static_cast<int> (y));
        const float fx = x - ix, fy = y - iy;
        // Older samples fade quietly; the newest are the light, in one fixed window.
        const float age = static_cast<float> (i + 1) / static_cast<float> (snapshot.samples.size());
        const float weight = 0.12f + 0.88f * age * age;
        const auto add = [&] (int dx, int dy, float amount)
        { ink[static_cast<std::size_t> ((iy + dy) * pixels + ix + dx)] += amount * weight; };
        add (0, 0, (1 - fx) * (1 - fy)); add (1, 0, fx * (1 - fy));
        add (0, 1, (1 - fx) * fy); add (1, 1, fx * fy);
    }
    space_mist::render (buffers, raster);
    rasterDirty = false;
}
}

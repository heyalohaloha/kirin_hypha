#pragma once
#include "HyphaDisplaySettings.h"
#include "HyphaAbsoluteRun.h"
#include "HyphaSpectrumPresentation.h"
#include "HyphaSpectrumPeaks.h"
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_display_ffi.h"
#include <cmath>
#include <optional>
#include <limits>

namespace hypha::spectrum_display
{
using Bins = std::array<float, KIRIN_SPECTRUM_BAND_COUNT>;
using Validity = std::array<uint8_t, KIRIN_SPECTRUM_BAND_COUNT>;

inline float tiltAt (size_t band, float minimumHz, float maximumHz, float dbPerOct) noexcept
{
    return dbPerOct <= 0 ? 0 : dbPerOct * std::log2 (minimumHz / 1000.0f)
        + dbPerOct * std::log2 (maximumHz / minimumHz) * (static_cast<float> (band) + 0.5f) / 256.0f;
}
inline Bins spatial (const Bins& source, float minimumHz, float maximumHz, int choice,
                     const Validity* valid = nullptr)
{
    if (choice == 0)
    {
        float raw[KIRIN_SPECTRUM_BAND_COUNT];
        std::copy (source.begin(), source.end(), raw);
        auto result = spectrum_presentation::calmLowFrequencies (raw,
            spectrum_presentation::lowFrequencyCalmWeights<KIRIN_SPECTRUM_BAND_COUNT> (minimumHz, maximumHz));
        // Never smooth across an unmeasured band, including the established low-band filter.
        if (valid)
            for (size_t i = 0; i < source.size(); ++i)
                for (size_t j = i > 2 ? i - 2 : 0; j <= std::min (i + 2, source.size() - 1); ++j)
                    if ((*valid)[j] == 0) { result[i] = source[i]; break; }
        return result;
    }
    if (choice == 1) return source;
    if (choice >= 5) return spectrum_presentation::smoothWidening (source, minimumHz, maximumHz,
        std::array<float, 3> { 1.0f / 24, 1.0f / 12, 1.0f / 6 }[(size_t) std::min (choice, 7) - 5], valid);
    const auto widthOct = std::array<float, 5> { 0, 0, 1.0f / 24, 1.0f / 12, 1.0f / 6 }[(size_t) choice];
    const auto radius = widthOct * 0.5f * 256 / std::log2 (maximumHz / minimumHz);
    Bins output = source;
    for (size_t i = 0; i < source.size(); ++i)
    {
        if (valid && (*valid)[i] == 0) continue;
        float sum = source[i], weight = 1;
        for (int direction : { -1, 1 })
            for (int step = 1; step < radius + 1; ++step)
            {
                const auto at = static_cast<int> (i) + direction * step;
                if (at < 0 || at >= static_cast<int> (source.size()) || (valid && (*valid)[(size_t) at] == 0)) break;
                const auto part = std::clamp (radius + 1 - step, 0.0f, 1.0f);
                sum += source[(size_t) at] * part; weight += part;
            }
        output[i] = sum / weight;
    }
    return output;
}

// Keep a whole set of factual peak labels for one second. The picture may continue moving;
// the selected notes, order, frequencies and levels remain readable until the next reading.
class PeakReadout
{
public:
    void clear() noexcept { peaks = {}; updated = 0; endSample = 0; initialized = false; }
    bool update (const Bins& values, float minimumHz, float maximumHz, double now, int64_t measuredEnd = 0, float windowSeconds = 0.f)
    {
        if (initialized && now - updated < 1000.0) return false;
        Bins hz;
        for (size_t i = 0; i < hz.size(); ++i)
            hz[i] = minimumHz * std::pow (maximumHz / minimumHz, (static_cast<float> (i) + 0.5f) / 256);
        peaks = spectrum_peaks::find (hz.data(), values.data(), values.size(),windowSeconds);
        updated = now; endSample = measuredEnd; initialized = true; return true;
    }
    spectrum_peaks::Peaks peaks;
    double updated = 0;
    int64_t endSample = 0;
    bool ready() const noexcept { return initialized; }
private:
    bool initialized = false;
};

class PsbMotion
{
public:
    static double ceilingFor (const std::array<double, 20>& values, bool delta) noexcept
    {
        double peak = 0;
        for (const auto value : values) peak = std::max (peak, delta ? std::abs (value) : value);
        const auto step = delta ? 0.01 : 0.05;
        return std::min (1.0, std::max (delta ? 0.02 : 0.10, std::ceil (peak / step) * step));
    }
    void clear() noexcept
    { warming = {}; ready = false; latestValid.reset(); stopFence.reset(); shown.fill (0); ceiling = 0; }
    void stop() noexcept
    {
        if (latestValid) stopFence = latestValid;
        ready = false;
    }
    bool waitForRun (const KirinPsbView& frame, double now)
    {
        if (frame.is_delta || frame.has_data || frame.status != KIRIN_SPECTRUM_WARMING_UP)
            return false;
        if (! frame.reserved && ! warming.active && (! latestValid || latestValid->delta)) return false;
        warming.observe (latestValid && ! latestValid->delta ? latestValid->run : 0, frame.reserved, now);
        return true;
    }
    bool expire (double now)
    {
        if (! warming.expire (now) || ! ready) return false;
        ready = false;
        return true;
    }
    bool held() const noexcept { return warming.held && latestValid && ! latestValid->delta; }
    bool olderThanLatest (const KirinPsbView& frame) const noexcept
    {
        if (! frame.is_delta && warming.rejects (frame.reserved)) return true;
        if (! latestValid || latestValid->delta != frame.is_delta) return false;
        if (! frame.is_delta && warming.active && frame.reserved == latestValid->run
            && frame.presentation_end_samples == latestValid->end) return true;
        return absolute_run::compare (latestValid->run, latestValid->end, scopeOf (frame).run,
                                      frame.presentation_end_samples,
                                      ! stopFence && sameScope (scopeOf (frame), *latestValid))
            == absolute_run::Order::stale;
    }
    bool accept (const KirinPsbView& frame, bool valid, double now)
    {
        if (valid && stopFence && sameScope (scopeOf (frame), *stopFence)
            && frame.presentation_end_samples == stopFence->end)
            return false;
        warming = {};
        if (valid) stopFence.reset();
        const bool continuous = ready && valid && sameScope (scopeOf (frame), scopeOf (previous))
            && frame.presentation_end_samples >= previous.presentation_end_samples
            && static_cast<std::uint64_t> (frame.presentation_end_samples)
                - static_cast<std::uint64_t> (previous.presentation_end_samples) <= frame.aperture_samples;
        std::copy (std::begin (frame.shares), std::end (frame.shares), target.begin());
        targetCeiling = ceilingFor (target, frame.is_delta != 0);
        if (! continuous) { shown = target; ceiling = targetCeiling; lastTick = now; }
        previous = frame; ready = valid;
        if (valid) latestValid = scopeOf (frame);
        return valid;
    }
    bool advance (double now)
    {
        if (! ready || now <= lastTick) return false;
        const auto response = -std::expm1 (-(now - lastTick) / 80.0);
        lastTick = now;
        const auto beforeCeiling = ceiling;
        ceiling += (targetCeiling - ceiling) * response;
        if (std::abs (targetCeiling - ceiling) < 1.0e-8) ceiling = targetCeiling;
        bool changed = std::abs (beforeCeiling - ceiling) > 0;
        for (size_t i = 0; i < shown.size(); ++i)
        {
            const auto before = shown[i];
            shown[i] += (target[i] - shown[i]) * response;
            if (std::abs (target[i] - shown[i]) < 1.0e-8) shown[i] = target[i];
            changed = changed || std::abs (before - shown[i]) > 0.0;
        }
        return changed;
    }
    std::array<double, 20> shown {};
    double ceiling = 0;
private:
    struct Evidence
    {
        std::int64_t epoch, end;
        std::uint32_t rate, run;
        std::uint8_t channels, delta;
    };
    static Evidence scopeOf (const KirinPsbView& frame) noexcept
    {
        return { frame.state_epoch_samples, frame.presentation_end_samples, frame.sample_rate,
                 frame.is_delta ? 0u : frame.reserved, frame.channels, frame.is_delta };
    }
    static bool sameScope (const Evidence& a, const Evidence& b) noexcept
    {
        return a.run == b.run && a.epoch == b.epoch && a.rate == b.rate && a.channels == b.channels && a.delta == b.delta;
    }
    std::array<double, 20> target {};
    KirinPsbView previous {};
    absolute_run::Warming warming;
    std::optional<Evidence> latestValid;
    std::optional<Evidence> stopFence;
    double lastTick = 0, targetCeiling = 0;
    bool ready = false;
};

inline float cachePixelScale (juce::Graphics& g)
{
    const auto dpi = g.getInternalContext().getPhysicalPixelScaleFactor();
    // std::clamp does not turn NaN into a finite value.
    return std::isfinite (dpi) ? std::clamp (dpi, 1.0f, 4.0f) : 1.0f;
}

// Keep ARGB row/bitmap byte counts representable before converting canvas dimensions.
inline std::optional<juce::Point<int>> rasterSize (juce::Rectangle<float> plot, float dpi) noexcept
{
    const auto width = std::ceil (plot.getWidth() * dpi);
    const auto height = std::ceil (plot.getHeight() * dpi);
    constexpr auto maxPixels = double (std::numeric_limits<int>::max()) / 4.0;
    if (! std::isfinite (width) || ! std::isfinite (height)
        || width < 1 || height < 1 || double (width) * double (height) > maxPixels)
        return std::nullopt;
    return juce::Point<int> { static_cast<int> (width), static_cast<int> (height) };
}

// Only the measured background is cached. Live curves, probes and labels are painted every
// frame. The instance owns the image, so one editor cannot invalidate another editor's field.
class Backdrop
{
public:
    void invalidate() { image = {}; }
    template <typename Draw>
    void paint (juce::Graphics& g, juce::Rectangle<float> plot, uint64_t revision,
                display_settings::Values settings, Draw&& draw)
    {
        if (! enabled) { draw (g); ++builds; return; }
        const auto dpi = cachePixelScale (g);
        if (needs (plot, revision, settings, dpi))
        {
            prepare (plot, dpi);
            if (! image.isValid()) { draw (g); ++builds; return; }
            juce::Graphics target (image);
            target.addTransform (juce::AffineTransform::translation (-plot.getX(), -plot.getY()).scaled (dpi));
            draw (target);
            remember (plot, revision, settings, dpi);
        }
        g.drawImage (image, plot);
    }
    // The terrain already rasterizes its pixels. Keep that raster itself, avoiding a second
    // full-size image and compositing pass at every 30 Hz observation.
    template <typename Draw>
    bool paintRaster (juce::Graphics& g, juce::Rectangle<float> plot, uint64_t revision,
                      display_settings::Values settings, Draw&& draw)
    {
        const auto dpi = cachePixelScale (g);
        if (needs (plot, revision, settings, dpi))
        {
            prepare (plot, dpi);
            if (! image.isValid() || ! draw (image, dpi))
            {
                image = {};
                return false; // The caller retains its flat history fallback.
            }
            remember (plot, revision, settings, dpi);
        }
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (plot.toNearestInt());
        g.setOpacity (1);
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.drawImage (image, { plot.getX(), plot.getY(), static_cast<float> (image.getWidth()) / dpi, static_cast<float> (image.getHeight()) / dpi });
        return true;
    }
    unsigned builds = 0;
    bool enabled = true;
private:
    bool needs (juce::Rectangle<float> plot, uint64_t revision, display_settings::Values settings, float dpi) const
    { return ! image.isValid() || plot != lastPlot || std::abs (dpi - lastDpi) > 0 || revision != lastRevision || settings != lastSettings; }
    void prepare (juce::Rectangle<float> plot, float dpi)
    {
        const auto size = rasterSize (plot, dpi);
        if (! size) { image = {}; return; }
        const auto width = size->x, height = size->y;
        if (! image.isValid() || image.getWidth() != width || image.getHeight() != height)
            image = juce::Image (juce::Image::ARGB, width, height, true);
        else
            image.clear (image.getBounds());
    }
    void remember (juce::Rectangle<float> plot, uint64_t revision, display_settings::Values settings, float dpi)
    { lastPlot = plot; lastDpi = dpi; lastRevision = revision; lastSettings = settings; ++builds; }
    juce::Image image;
    juce::Rectangle<float> lastPlot;
    float lastDpi = 0;
    uint64_t lastRevision = 0;
    display_settings::Values lastSettings;
};
}

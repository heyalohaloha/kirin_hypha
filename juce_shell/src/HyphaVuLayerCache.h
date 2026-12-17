#pragma once

#include "HyphaHybridVuPainter.h"
#include "HyphaObservationEquality.h"
#include "HyphaVuNeedlePainter.h"
#include <cmath>
#include <limits>

namespace hypha::hybrid_vu
{
// Static face and a publication-rate composite are retained separately. Frame paints only
// copy the composite and draw the two needles.
class LayerCache
{
public:
    std::size_t staticBuildsForTest() const noexcept { return staticBuilds; }
    void paint (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state,
                float scale, float left, float right)
    {
        if (bounds.isEmpty()) return;
        // Physical pixels per point. The cap bounds the three retained images; past it (a large
        // magnification on a Retina display) the face is scaled up rather than redrawn.
        scale = std::isfinite (scale) ? juce::jlimit (1.0f, 4.0f, scale) : 1.0f;
        const juce::Point<int> requestedSize (bounds.getWidth(), bounds.getHeight());
        const bool staticChanged = ! ready || size != requestedSize || pixelScale != scale
            || role != state.role || presentation != state.presentation || jungle != state.jungle
            || calibration != state.calibrationDbfs || material != state.material;
        const bool captionChanged = staticChanged || channels != state.meter.channels;
        const bool dynamicChanged = captionChanged || ! observation_equality::same (meter, state.meter)
            || ! observation_equality::same (watch, state.watch)
            || currentAvailable != state.currentAvailable || cumulativeAvailable != state.cumulativeAvailable
            || watchAvailable != state.watchAvailable || shortTerm != state.shortTermLoudness
            || recording != state.recording || connectionText != state.connectionText
            || connectionColour != state.connectionColour;
        const juce::Rectangle<int> local (0, 0, bounds.getWidth(), bounds.getHeight());
        const bool ivory = state.material == meter_material::Material::ivory;
        const auto paintDirect = [&] {
            ready = false;
            juce::Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (bounds);
            if (ivory) paintIvoryWindowStatic (g, bounds, state);
            else paintVuStatic (g, bounds, state);
            paintVuDynamic (g, bounds, state);
            if (! ivory) paintDialLayer (g, bounds, state, false);
            paintNeedles (g, bounds, state, left, right);
            paintDialLayer (g, bounds, state, true);
        };
        if (staticChanged)
        {
            ++staticBuilds;
            size = requestedSize; pixelScale = scale; role = state.role;
            presentation = state.presentation; jungle = state.jungle;
            calibration = state.calibrationDbfs; material = state.material;
            staticImage = makeImage (size, scale);
            if (! staticImage.isValid()) { paintDirect(); return; }
            juce::Graphics layer (staticImage);
            layer.addTransform (juce::AffineTransform::scale (scale));
            if (ivory)
            {
                dialBackground = {};
                paintIvoryWindowStatic (layer, local, state);
            }
            else
            {
                paintVuStatic (layer, local, state);
                dialBackground = makeImage (size, scale);
                if (! dialBackground.isValid()) { paintDirect(); return; }
                juce::Graphics dialBack (dialBackground);
                dialBack.addTransform (juce::AffineTransform::scale (scale));
                paintDialLayer (dialBack, local, state, false);
            }
        }
        if (captionChanged)
        {
            channels = state.meter.channels;
            dialCaption = makeImage (size, scale);
            if (! dialCaption.isValid()) { paintDirect(); return; }
            juce::Graphics caption (dialCaption);
            caption.addTransform (juce::AffineTransform::scale (scale));
            paintDialLayer (caption, local, state, true);
        }
        if (dynamicChanged)
        {
            meter = state.meter; watch = state.watch;
            currentAvailable = state.currentAvailable; cumulativeAvailable = state.cumulativeAvailable;
            watchAvailable = state.watchAvailable; shortTerm = state.shortTermLoudness;
            recording = state.recording; connectionText = state.connectionText;
            connectionColour = state.connectionColour;
            composite = staticImage.createCopy();
            if (! composite.isValid()) { paintDirect(); return; }
            {
                juce::Graphics layer (composite);
                layer.addTransform (juce::AffineTransform::scale (scale));
                paintVuDynamic (layer, local, state);
            }
            if (!ivory)
            {
                juce::Graphics pixels (composite);
                pixels.drawImageAt (dialBackground, 0, 0);
            }
        }
        ready = true;
        g.drawImage (composite, bounds.toFloat(), juce::RectanglePlacement::stretchToFit);
        paintNeedles (g, bounds, state, left, right);
        g.drawImage (dialCaption, bounds.toFloat(), juce::RectanglePlacement::stretchToFit);
    }

private:
    static juce::Image makeImage (juce::Point<int> size, float scale)
    {
        const auto width = std::ceil (double (size.x) * scale);
        const auto height = std::ceil (double (size.y) * scale);
        // As for the frequency raster, only allocate representable ARGB dimensions.
        constexpr auto maxPixels = double (std::numeric_limits<int>::max()) / 4.0;
        if (! std::isfinite (width) || ! std::isfinite (height)
            || width < 1 || height < 1 || width * height > maxPixels) return {};
        return { juce::Image::ARGB, juce::jmax (1, juce::roundToInt (size.x * scale)),
                 juce::jmax (1, juce::roundToInt (size.y * scale)), true };
    }
    juce::Image staticImage, dialBackground, dialCaption, composite;
    juce::Point<int> size;
    float pixelScale = 0.0f;
    observatory::Role role = observatory::Role::pre;
    presentation::Context presentation;
    meter_material::Material material = meter_material::Material::glass;
    std::size_t staticBuilds = 0;
    bool ready = false, jungle = false, currentAvailable = false, cumulativeAvailable = false;
    bool watchAvailable = false, shortTerm = false, recording = false;
    int calibration = 0, channels = 0;
    KirinMeterSession meter {};
    KirinWatchDisplay watch {};
    juce::String connectionText;
    juce::Colour connectionColour;
};
}

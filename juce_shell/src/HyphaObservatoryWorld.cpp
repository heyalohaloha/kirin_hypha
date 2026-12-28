#include "HyphaObservatoryWorld.h"

#include <BinaryData.h>

#include "HyphaKeptArt.h"
#include "HyphaTheme.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaJungleMaterial.h"

#include <array>
#include <cmath>

namespace hypha::observatory_world
{
namespace
{
juce::Image sharedBackdropImage()
{
    return kept_art::picture (kept_art::Item::understory, BinaryData::observatory_understory_png,
                              static_cast<size_t> (BinaryData::observatory_understory_pngSize));
}

juce::Image sharedHyphaSpecimenImage()
{
    return kept_art::picture (kept_art::Item::mycelium, BinaryData::bg_mycelium_png,
                              static_cast<size_t> (BinaryData::bg_mycelium_pngSize));
}

juce::Image sharedHyphaSpecimenVariant (size_t index)
{
    using Variants = std::array<juce::Image, 4>;
    const auto variants = kept_art::Store::get<Variants> (kept_art::Item::myceliumSizes, []
    {
        const auto source = sharedHyphaSpecimenImage();
        return Variants {
            source.rescaled (174, 116, juce::Graphics::mediumResamplingQuality),
            source.rescaled (240, 160, juce::Graphics::mediumResamplingQuality),
            source.rescaled (270, 180, juce::Graphics::mediumResamplingQuality),
            source,
        };
    });
    return (*variants)[index];
}

size_t densityIndex (observatory::Density density) noexcept
{
    return density == observatory::Density::compact ? 0u
         : density == observatory::Density::focused ? 1u
         : density == observatory::Density::standard ? 2u : 3u;
}

float visualScale (const State& state) noexcept
{
    return state.density == observatory::Density::compact ? 0.62f
         : state.density == observatory::Density::focused ? 0.78f
         : state.density == observatory::Density::standard ? 0.90f : 1.0f;
}

void paintTimeStrata (juce::Graphics& g, juce::Rectangle<float> area, const State& state)
{
    const float scale = visualScale (state);
    const float depth = area.getHeight() * (0.20f + 0.18f * state.energy);
    for (int layer = 0; layer < 5; ++layer)
    {
        const float proportion = static_cast<float> (layer) / 4.0f;
        const float y = area.getBottom() - depth * proportion;
        juce::Path stratum;
        stratum.startNewSubPath (area.getX(), y);
        stratum.cubicTo (area.getX() + area.getWidth() * (0.24f + state.direction * 0.03f),
                         y - depth * 0.10f,
                         area.getX() + area.getWidth() * (0.66f + state.direction * 0.04f),
                         y + depth * 0.08f,
                         area.getRight(), y - depth * 0.04f);
        g.setColour ((layer % 2 == 0 ? COL_FLORA : COL_SPECTRUM_POST)
                         .withAlpha ((0.028f + state.energy * 0.030f) * scale));
        g.strokePath (stratum, juce::PathStrokeType (0.55f + proportion * 0.35f));
    }
}

void paintFrequencyRoots (juce::Graphics& g, juce::Rectangle<float> area, const State& state)
{
    const float scale = visualScale (state);
    for (int route = 0; route < 6; ++route)
    {
        const float lane = static_cast<float> (route + 1) / 7.0f;
        const float startY = area.getBottom() - area.getHeight() * lane * 0.55f;
        const float endY = area.getY() + area.getHeight() * (0.14f + lane * 0.62f);
        juce::Path root;
        root.startNewSubPath (area.getX(), startY);
        root.cubicTo (area.getX() + area.getWidth() * 0.24f,
                      startY - area.getHeight() * (0.04f + lane * 0.03f),
                      area.getX() + area.getWidth() * 0.69f,
                      endY + area.getHeight() * (0.05f - lane * 0.02f),
                      area.getRight(), endY);
        g.setColour ((route % 2 == 0 ? COL_SPECTRUM_PRE : COL_FLORA)
                         .withAlpha ((0.026f + (state.active ? 0.018f : 0.0f)) * scale));
        g.strokePath (root, juce::PathStrokeType (0.55f + 0.12f * route));
        if (observatory::isFullDensity (state.density) && route > 0 && route < 5)
        {
            const float nodeX = area.getX() + area.getWidth() * (0.18f + 0.15f * route);
            const float nodeY = startY + (endY - startY) * (0.22f + 0.10f * route);
            g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.08f + state.energy * 0.05f));
            g.fillEllipse (nodeX - 1.4f, nodeY - 1.4f, 2.8f, 2.8f);
        }
    }
}

void paintSpaceMembrane (juce::Graphics& g, juce::Rectangle<float> area, const State& state)
{
    if (! state.active)
        return;
    auto membrane = area.reduced (area.getWidth() * 0.17f, area.getHeight() * 0.12f);
    for (int layer = 0; layer < 4; ++layer)
    {
        const float inset = static_cast<float> (layer) * membrane.getHeight() * 0.075f;
        const auto field = membrane.reduced (inset, inset * 0.60f);
        juce::Path shell;
        shell.startNewSubPath (field.getX(), field.getCentreY());
        shell.cubicTo (field.getX() + field.getWidth() * 0.23f, field.getY(),
                       field.getX() + field.getWidth() * 0.77f, field.getY(),
                       field.getRight(), field.getCentreY());
        shell.cubicTo (field.getX() + field.getWidth() * 0.77f, field.getBottom(),
                       field.getX() + field.getWidth() * 0.23f, field.getBottom(),
                       field.getX(), field.getCentreY());
        g.setColour ((layer % 2 == 0 ? COL_SPECTRUM_POST : COL_FLORA)
                         .withAlpha (0.025f + state.energy * 0.025f));
        g.strokePath (shell, juce::PathStrokeType (0.7f + layer * 0.18f));
    }
}

void paintReferenceBridge (juce::Graphics& g, juce::Rectangle<float> area, const State& state)
{
    const float alpha = state.active ? 0.11f : 0.055f;
    for (int strand = 0; strand < 4; ++strand)
    {
        const float offset = (static_cast<float> (strand) - 1.5f) * area.getHeight() * 0.055f;
        juce::Path path;
        path.startNewSubPath (area.getX() + area.getWidth() * 0.12f,
                              area.getCentreY() + offset);
        path.cubicTo (area.getX() + area.getWidth() * 0.36f,
                      area.getCentreY() - offset * 1.8f,
                      area.getX() + area.getWidth() * 0.64f,
                      area.getCentreY() + offset * 1.8f,
                      area.getRight() - area.getWidth() * 0.12f,
                      area.getCentreY() - offset);
        g.setColour ((strand % 2 == 0 ? COL_FLORA : COL_SPECTRUM_POST).withAlpha (alpha));
        g.strokePath (path, juce::PathStrokeType (0.55f + 0.12f * strand));
    }
}
}

Backdrop::Backdrop()
{
    image = sharedBackdropImage();
    hyphaSpecimen = sharedHyphaSpecimenImage();
}

juce::Rectangle<float> aspectFillSourceBounds (int sourceWidth, int sourceHeight,
                                                int targetWidth, int targetHeight) noexcept
{
    if (sourceWidth <= 0 || sourceHeight <= 0 || targetWidth <= 0 || targetHeight <= 0)
        return {};
    const auto sourceAspect = static_cast<float> (sourceWidth)
                            / static_cast<float> (sourceHeight);
    const auto targetAspect = static_cast<float> (targetWidth)
                            / static_cast<float> (targetHeight);
    if (sourceAspect > targetAspect)
    {
        const auto width = static_cast<float> (sourceHeight) * targetAspect;
        return { (static_cast<float> (sourceWidth) - width) * 0.5f,
                 0.0f, width, static_cast<float> (sourceHeight) };
    }
    const auto height = static_cast<float> (sourceWidth) / targetAspect;
    return { 0.0f, (static_cast<float> (sourceHeight) - height) * 0.5f,
             static_cast<float> (sourceWidth), height };
}

void drawAspectFill (juce::Graphics& g, const juce::Image& sourceImage,
                     juce::Rectangle<int> target)
{
    if (! sourceImage.isValid() || target.isEmpty())
        return;
    const auto source = aspectFillSourceBounds (
        sourceImage.getWidth(), sourceImage.getHeight(), target.getWidth(), target.getHeight());
    g.drawImage (sourceImage, target.getX(), target.getY(), target.getWidth(), target.getHeight(),
                 juce::roundToInt (source.getX()), juce::roundToInt (source.getY()),
                 juce::roundToInt (source.getWidth()), juce::roundToInt (source.getHeight()),
                 false);
}

void Backdrop::draw (juce::Graphics& g, juce::Rectangle<int> area, const State& state) const
{
    const auto opacity = juce::jlimit (0.0f, 1.0f, backdropOpacity (state));
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const double pixels = static_cast<double> (area.getWidth()) * area.getHeight()
                        * scale * scale;
    if (! image.isValid() || area.isEmpty() || ! std::isfinite (scale) || scale <= 0.0f
        || pixels > 16'777'216.0)
    {
        g.setColour (BG);
        g.fillRect (area);
        if (! image.isValid() || area.isEmpty())
            return;
        juce::Graphics::ScopedSaveState saved (g);
        g.setOpacity (opacity);
        drawAspectFill (g, image, area);
        return;
    }
    // The whole backdrop, BG under the texture at this state's opacity, is one opaque image at
    // device resolution. CoreGraphics draws an image with an opacity below one through a slow path
    // (about 26 ms for 1800 x 1200 against 1.5 ms opaque), so the opacity is baked in once, when
    // the state or size changes, and every paint copies pixels.
    const juce::Point<int> logicalSize (area.getWidth(), area.getHeight());
    if (! scaledBackdrop.isValid() || scaledBackdropLogicalSize != logicalSize
        || std::abs (scaledBackdropPixelScale - scale) > 1.0e-6f
        || std::abs (scaledBackdropOpacity - opacity) > 1.0e-6f)
    {
        scaledBackdrop = juce::Image (juce::Image::ARGB,
            juce::jmax (1, juce::roundToInt (area.getWidth() * scale)),
            juce::jmax (1, juce::roundToInt (area.getHeight() * scale)), true);
        juce::Graphics composite (scaledBackdrop);
        composite.addTransform (juce::AffineTransform::scale (scale));
        composite.setColour (BG);
        composite.fillRect (area.withPosition (0, 0));
        composite.setOpacity (opacity);
        drawAspectFill (composite, image, area.withPosition (0, 0));
        scaledBackdropLogicalSize = logicalSize;
        scaledBackdropPixelScale = scale;
        scaledBackdropOpacity = opacity;
    }
    juce::Graphics::ScopedSaveState saved (g);
    g.setOpacity (1.0f);
    // Already device resolution: one image pixel per device pixel, never smoothed.
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (scaledBackdrop, area.toFloat());
}

void Backdrop::drawDomainBed (juce::Graphics& g, juce::Rectangle<int> area,
                              const State& state) const
{
    if (area.isEmpty()) return;
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto rasterArea = area.expanded (4);
    const double pixels = static_cast<double> (rasterArea.getWidth())
                        * rasterArea.getHeight() * scale * scale;
    if (! std::isfinite (scale) || scale <= 0.0f || pixels > 16'777'216.0)
    {
        paintDomainBed (g, area, state);
        return;
    }
    const juce::Point<int> size (rasterArea.getWidth(), rasterArea.getHeight());
    // FREQ and SPACE do not use balance; Reference uses neither balance nor energy.
    auto keyState = state;
    if (state.domain == observatory::Domain::frequency || state.domain == observatory::Domain::space
        || state.domain == observatory::Domain::reference) keyState.direction = 0.0f;
    if (state.domain == observatory::Domain::reference) keyState.energy = 0.0f;
    const bool sameState = keyState.domain == domainBedState.domain
        && state.density == domainBedState.density && state.active == domainBedState.active
        && state.capture == domainBedState.capture
        && std::abs (keyState.energy - domainBedState.energy) <= 0.0f
        && std::abs (keyState.direction - domainBedState.direction) <= 0.0f;
    if (! domainBed.isValid() || domainBedSize != size || ! sameState
        || std::abs (domainBedPixelScale - scale) > 1.0e-6f)
    {
        domainBed = juce::Image (juce::Image::ARGB,
            juce::jmax (1, juce::roundToInt (size.x * scale)),
            juce::jmax (1, juce::roundToInt (size.y * scale)), true);
        juce::Graphics layer (domainBed);
        layer.addTransform (juce::AffineTransform::scale (scale));
        paintDomainBed (layer, area.withPosition (4, 4), state);
        domainBedSize = size;
        domainBedPixelScale = scale;
        domainBedState = keyState;
    }
    juce::Graphics::ScopedSaveState saved (g);
    g.setOpacity (1.0f);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality); // device resolution
    g.drawImage (domainBed, rasterArea.toFloat());
}

void Backdrop::drawHyphaSpecimen (juce::Graphics& g,
                                  juce::Rectangle<int> area,
                                  const State& state) const
{
    if (state.domain != observatory::Domain::time
        || ! hyphaSpecimen.isValid() || area.isEmpty())
        return;

    const auto index = densityIndex (state.density);
    const auto specimen = sharedHyphaSpecimenVariant (index);
    const int x = area.getCentreX() - specimen.getWidth() / 2;
    const int y = area.getBottom() - specimen.getHeight();
    const float roleOpacity = state.role == observatory::Role::pre ? 0.72f : 1.0f;
    const auto opacity = juce::jlimit (0.0f, 1.0f, (state.active ? 0.76f : 0.42f) * roleOpacity
                                                   * (state.jungle ? 1.10f : 1.0f));
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    juce::Graphics::ScopedSaveState saved (g);
    if (! std::isfinite (scale) || scale <= 0.0f || scale > 8.0f)
    {
        g.setOpacity (opacity);
        g.drawImageAt (specimen, x, y, false);
        return;
    }
    // As the backdrop: the opacity is baked into a device-resolution image, drawn opaque-fast.
    if (! specimenComposite.isValid() || specimenIndex != index
        || std::abs (specimenPixelScale - scale) > 1.0e-6f || std::abs (specimenOpacity - opacity) > 1.0e-6f)
    {
        specimenComposite = juce::Image (juce::Image::ARGB,
            juce::jmax (1, juce::roundToInt ((float) specimen.getWidth() * scale)),
            juce::jmax (1, juce::roundToInt ((float) specimen.getHeight() * scale)), true);
        juce::Graphics composite (specimenComposite);
        composite.addTransform (juce::AffineTransform::scale (scale));
        composite.setOpacity (opacity);
        composite.drawImageAt (specimen, 0, 0, false);
        specimenIndex = index;
        specimenPixelScale = scale;
        specimenOpacity = opacity;
    }
    g.setOpacity (1.0f);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (specimenComposite, juce::Rectangle<int> (x, y, specimen.getWidth(), specimen.getHeight()).toFloat());
}

void paintDomainBed (juce::Graphics& g, juce::Rectangle<int> area, const State& state)
{
    if (area.isEmpty())
        return;
    auto field = area.reduced (2).toFloat();
    if (state.domain == observatory::Domain::time)
        paintTimeStrata (g, field, state);
    else if (state.domain == observatory::Domain::level
             && (state.capture
                 || observatory::isFullDensity (state.density)))
    {
        const auto historyFraction = field.getWidth() > field.getHeight() ? 0.40f : 0.32f;
        paintTimeStrata (g, field.removeFromBottom (
            field.getHeight() * historyFraction), state);
    }
    else if (state.domain == observatory::Domain::frequency)
        paintFrequencyRoots (g, field, state);
    else if (state.domain == observatory::Domain::space)
        paintSpaceMembrane (g, field, state);
    else if (state.domain == observatory::Domain::reference)
        paintReferenceBridge (g, field, state);
}

void paintPlateFrame (juce::Graphics& g, juce::Rectangle<int> area, const State& state)
{
    const auto outer = area.toFloat().reduced (1.0f);
    surface_material::paintInstrumentFrame (g, outer, state.capture);
    if (state.jungle)
        jungle_material::paintInstrumentAcceleration (
            g, outer, state.role, state.density, state.capture);

    if (! state.capture)
        return;
    const float tick = juce::jlimit (8.0f, 18.0f, outer.getWidth() * 0.025f);
    for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex)
    {
        const bool left = cornerIndex % 2 == 0;
        const bool top = cornerIndex < 2;
        const juce::Point<float> corner {
            left ? outer.getX() : outer.getRight(),
            top ? outer.getY() : outer.getBottom()
        };
        const float xDirection = left ? 1.0f : -1.0f;
        const float yDirection = top ? 1.0f : -1.0f;
        g.setColour (COL_FLORA.withAlpha (0.52f));
        g.drawLine (corner.x, corner.y, corner.x + xDirection * tick, corner.y, 1.0f);
        g.drawLine (corner.x, corner.y, corner.x, corner.y + yDirection * tick, 1.0f);
    }
}

void paintPairRoot (juce::Graphics& g, juce::Rectangle<int> area, const State& state,
                    juce::Colour connectionColour)
{
    if (state.connection != observatory::ConnectionState::paired || area.isEmpty())
        return;
    const auto bounds = area.toFloat().reduced (2.0f);
    juce::Path root;
    root.startNewSubPath (bounds.getX(), bounds.getCentreY());
    root.cubicTo (bounds.getX() + bounds.getWidth() * 0.25f, bounds.getY(),
                  bounds.getX() + bounds.getWidth() * 0.62f, bounds.getBottom(),
                  bounds.getRight() - 4.0f, bounds.getCentreY());
    g.setColour (connectionColour.withAlpha (0.20f));
    g.strokePath (root, juce::PathStrokeType (0.8f));
    g.setColour (connectionColour.withAlpha (0.30f));
    g.fillEllipse (bounds.getX() - 1.4f, bounds.getCentreY() - 1.4f, 2.8f, 2.8f);
}

void paintHyphaAperture (juce::Graphics& g, juce::Rectangle<int> area, const State& state,
                         juce::Colour connectionColour)
{
    if (area.isEmpty())
        return;
    const auto diameter = juce::jlimit (10.0f, 16.0f, area.getHeight() * 0.42f);
    const auto centre = juce::Point<float> (area.getX() + 7.5f,
                                            static_cast<float> (area.getCentreY()));
    const auto aperture = juce::Rectangle<float> (diameter, diameter).withCentre (centre);
    const auto signalAlpha = state.active ? 0.38f : 0.16f;
    g.setColour (COL_FLORA.withAlpha (0.12f));
    g.fillEllipse (aperture.expanded (2.0f));
    g.setColour (COL_MUTED.withAlpha (0.52f));
    g.drawEllipse (aperture, 0.75f);
    g.setColour ((state.active ? COL_SPECTRUM_POST : COL_MUTED).withAlpha (signalAlpha));
    g.fillEllipse (aperture.reduced (diameter * 0.29f));
    if (state.jungle)
        jungle_material::paintApertureAcceleration (g, aperture, state.role);

    const bool connected = state.connection == observatory::ConnectionState::paired
                        || state.connection == observatory::ConnectionState::source;
    if (! connected)
        return;
    juce::Path root;
    root.startNewSubPath (aperture.getRight() - 1.0f, centre.y);
    root.cubicTo (aperture.getRight() + 4.0f, centre.y - 3.0f,
                  aperture.getRight() + 7.0f, centre.y + 2.0f,
                  aperture.getRight() + 11.0f, centre.y);
    const auto sourceAlpha = state.connection == observatory::ConnectionState::source
        ? 0.22f : 0.32f;
    g.setColour (connectionColour.withAlpha (sourceAlpha));
    g.strokePath (root, juce::PathStrokeType (0.8f));
}

void paintGuideRoot (juce::Graphics& g, juce::Rectangle<int> area, const State& state)
{
    if (! state.guidePresent || area.isEmpty())
        return;
    const auto y = static_cast<float> (area.getBottom()) - 2.0f;
    juce::Path root;
    root.startNewSubPath (static_cast<float> (area.getX()) + 3.0f, y);
    root.cubicTo (area.getX() + area.getWidth() * 0.26f, y - 2.0f,
                  area.getX() + area.getWidth() * 0.72f, y + 1.0f,
                  static_cast<float> (area.getRight()) - 3.0f, y - 1.0f);
    g.setColour (COL_GUIDE.withAlpha (0.22f));
    g.strokePath (root, juce::PathStrokeType (0.65f));
}
}

#include "HyphaAttackStage.h"

#include <BinaryData.h>

#include "HyphaAttackDepth.h"
#include "HyphaDepthMaterial.h"
#include "HyphaKeptArt.h"
#include "HyphaMaterialCache.h"
#include "HyphaAttackUiContract.h"
#include "HyphaTheme.h"

namespace hypha::attack_stage
{
namespace
{
juce::Image myceliumBed()
{
    return kept_art::picture (kept_art::Item::mycelium, BinaryData::bg_mycelium_png,
                              static_cast<size_t> (BinaryData::bg_mycelium_pngSize));
}
}

static void paintMaterial (juce::Graphics& g, juce::Rectangle<float> area, float corner, float bed, bool vignette)
{
    if (area.getWidth() < 2.0f || area.getHeight() < 2.0f)
        return;
    const auto outer = area.reduced (0.5f);
    const auto radius = juce::jlimit (1.0f, juce::jmin (outer.getWidth(), outer.getHeight()) * 0.5f,
                                      corner);
    // The well is cut into the face: its upper lip casts a line of shadow onto the face.
    depth_material::paintCastShadowAbove (g, outer, radius, attack_depth::look().wellShadow * 0.9f);
    juce::ColourGradient depth (BG.darker (0.55f), outer.getCentreX(), outer.getY(),
                                BG.darker (0.82f), outer.getCentreX(), outer.getBottom(), false);
    g.setGradientFill (depth);
    g.fillRoundedRectangle (outer, radius);
    const auto image = myceliumBed();
    if (bed > 0.0f && image.isValid())
    {
        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (outer, radius);
        g.reduceClipRegion (clip);
        g.setOpacity (juce::jlimit (0.0f, 1.0f, bed));
        g.drawImage (image, outer, juce::RectanglePlacement (juce::RectanglePlacement::centred
                                                             | juce::RectanglePlacement::fillDestination));
    }
    // Deep-teal structural light, a continuous low top reflection and a sunken lower edge.
    g.setColour (juce::Colour (attack_ui::waveformColour).withAlpha (0.08f));
    g.drawRoundedRectangle (outer, radius, 0.7f);
    g.setColour (COL_NORMAL.withAlpha (0.05f));
    g.drawLine (outer.getX() + radius, outer.getY() + 0.6f,
                outer.getRight() - radius, outer.getY() + 0.6f, 0.6f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawLine (outer.getX() + radius, outer.getBottom() - 0.5f,
                outer.getRight() - radius, outer.getBottom() - 0.5f, 0.8f);
    attack_depth::paintWell (g, outer, radius, vignette);
}

void paint (juce::Graphics& g, juce::Rectangle<float> area, float corner, float bed, bool vignette)
{
    // A resize's equal-sized lanes share the same fixed well, as do later frames at a held
    // extent. The editor-owned surface store bounds both memory and entries. Canonical first
    // paint keeps the lip's fractional-DPI antialiasing unchanged on a hit; the top bleed
    // retains its half-point cast shadow. No measurement, font or key light enters this well.
    material_cache::draw (g, area, { 5, { corner, bed, vignette ? 1.0f : 0.0f, 0.0f } },
        { 1.0f, 0.0f },
        [=] (juce::Graphics& pixels, juce::Rectangle<float> extent) {
            paintMaterial (pixels, extent, corner, bed, vignette);
        }, {}, material_cache::InitialPaint::canonicalRaster);
}

// Measuring only: setFont builds the same font inline, as the typography source contract requires.
juce::Font trackedFont (const presentation::Context& context, typography::TextRole role,
                        float tracking)
{
    return monoFont (context, role, typography::Composition::visualization)
        .withExtraKerningFactor (tracking);
}
}

#include "HyphaReferenceComponent.h"
#include "HyphaKeyLight.h"

#include "HyphaTheme.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"

namespace hypha::reference_ui
{
Component::SideButton::SideButton (const juce::String& text) : juce::TextButton (text)
{
    setWantsKeyboardFocus (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setPresentationContext (presentationContext);
}

void Component::SideButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const key_light::Scope light (*this);
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    const bool selected = getToggleState();
    const bool interactive = ready && isEnabled();
    const bool separateTrial = getComponentID() == "reference-blind";
    const auto accent = separateTrial || attention ? COL_FLORA_BR : COL_SPECTRUM_DELTA_BR;
    surface_material::paintControl (g, area, highlighted && interactive, down && interactive, selected, accent, 4.0f);
    const bool unavailableRole = getComponentID() == "reference-b" || getComponentID() == "reference-ref";
    const bool legibleUnavailable = presentationContext.referenceCompact
        || (presentationContext.referenceCheck && ! unavailableRole) || separateTrial;
    g.setColour (! isEnabled() || ! ready ? (legibleUnavailable ? COL_TEXT_SECONDARY : COL_MUTED.interpolatedWith (COL_TEXT_SECONDARY, 0.55f))
                               : selected ? COL_OBSERVATORY_VALUE
                                          : separateTrial || attention ? COL_FLORA_BR : COL_NORMAL);
    g.setFont (minimumLabelFont (labelFont (presentationContext, typography::TextRole::action,
                          typography::Composition::information), 14.0f));
    const bool tallCApproval = presentationContext.referenceCheck && presentationContext.logicalWidth >= 600
        && getComponentID() == "reference-action" && getHeight() >= 24;
    const auto textBounds = tallCApproval ? getLocalBounds().reduced (2, 3) : getLocalBounds();
    if (! getProperties()["opens_menu"])
    {
        text_style::drawText (g, getButtonText(), textBounds, juce::Justification::centred);
        return;
    }
    // Drawn, not a font glyph: some faces have no small triangle and spilled out of the button.
    const auto font = g.getCurrentFont();
    const auto words = text_style::shownWidth (font, getButtonText());
    const auto left = (static_cast<float> (getWidth()) - words - 14.0f) * 0.5f;
    text_style::drawText (g, getButtonText(), textBounds.withTrimmedRight (14), juce::Justification::centred);
    surface_material::strokeMenuArrow (g, { left + words + 9.0f, static_cast<float> (getHeight()) * 0.5f + 2.0f }, 3.5f, 4.0f, 1.2f);
}
}

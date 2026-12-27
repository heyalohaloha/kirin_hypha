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
    text_style::drawText (g, getButtonText(), textBounds, juce::Justification::centred);
}
}

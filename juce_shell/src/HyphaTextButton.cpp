#include "HyphaTextButton.h"
#include "HyphaKeyLight.h"

#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"

namespace hypha
{
HyphaTextButton::HyphaTextButton (const juce::String& text, bool shouldDrawFrame,
                                 text_style::LabelPolicy policy)
    : juce::TextButton (text),
      framed (shouldDrawFrame), labelPolicy (policy)
{
    setWantsKeyboardFocus (true);
}

void HyphaTextButton::paintButton (juce::Graphics& g,
                                   bool shouldDrawButtonAsHighlighted,
                                   bool shouldDrawButtonAsDown)
{
    const key_light::Scope light (*this);
    shouldDrawButtonAsHighlighted = shouldDrawButtonAsHighlighted && isEnabled();
    shouldDrawButtonAsDown = shouldDrawButtonAsDown && isEnabled();
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    const auto textColour = findColour (getToggleState()
                                            ? juce::TextButton::textColourOnId
                                            : juce::TextButton::textColourOffId,
                                        true);

    if (framed)
        surface_material::paintControl (
            g, area, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown,
            getToggleState(), COL_FLORA_BR);

    g.setColour (isEnabled() ? textColour : COL_MUTED);
    if (largeRole.has_value())
    {
        const auto font = labelFont (presentationContext, *largeRole, typography::Composition::information);
        if (text_style::shownWidth (font, getButtonText(), labelPolicy) <= static_cast<float> (getWidth() - 24)
            && font.getHeight() <= static_cast<float> (getHeight() - 12))
        {
            g.setFont (labelFont (presentationContext, *largeRole, typography::Composition::information));
            text_style::drawText (g, getButtonText(), getLocalBounds().toFloat(), juce::Justification::centred, false, labelPolicy);
            return;
        }
    }
    g.setFont (monoFont (presentationContext, typography::TextRole::action));
    if (maximumLines > 1)
    {
        text_style::drawLines (g, getButtonText(), getLocalBounds().reduced (6, 2),
                               juce::Justification::centred, maximumLines, labelPolicy);
        return;
    }
    text_style::draw (g, getButtonText(), getLocalBounds().reduced (6, 2),
                      presentationContext, typography::TextRole::action,
                      juce::Justification::centred, 1, typography::Composition::shell, labelPolicy);
}
}

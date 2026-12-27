#pragma once
#include "HyphaWidgets.h"
namespace hypha::observatory
{
class Button final : public juce::TextButton
{
public:
    // What the button shows: its text, or a drawn menu arrow. The arrow is a path because JUCE 7
    // draws a label in one typeface with no fallback, and Windows' label fonts have no U+25BE:
    // the glyph showed there as an empty box.
    enum class Mark { none, menuArrow, footerNotice };
    Button (juce::String text, bool tabIn, Mark markIn = Mark::none);
    void setPresentationContext (presentation::Context next) noexcept
    {
        if (presentationContext == next) return;
        presentationContext = next;
        repaint();
    }
    // The one action the screen asks for. Marked only while it can be pressed.
    void setPrimary (bool next)
    {
        if (primary == next) return;
        primary = next;
        repaint();
    }
    bool isPrimary() const noexcept { return primary; }
    // The first thing to press once a measurement has finished: filled, so it leads a framed Save.
    void setLead (bool next)
    {
        if (lead == next) return;
        lead = next;
        repaint();
    }
    bool isLead() const noexcept { return lead; }
    // A page name is a proper name: it keeps its spelling in every language.
    void setFixedName (bool next) { if (fixedName == next) return; fixedName = next; repaint(); }
    // A button that stands alone in a large area may tell its words larger.
    void setLargeText (float height) { if (! juce::approximatelyEqual (largeText, height)) { largeText = height; repaint(); } }
    // A drawn mark or a wrapped notice does not draw its text on one line.
    bool drawsOwnShape() const noexcept { return mark != Mark::none; }
    float fontHeightForTest() const
    {
        return labelFont (presentationContext, typography::TextRole::action).getHeight();
    }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    // A pending operation is readable status, not a dimmed action to press again.
    void setStatusOnly (bool next)
    {
        if (statusOnly == next) return;
        statusOnly = next;
        setEnabled (! next);
        setWantsKeyboardFocus (! next);
        invalidateAccessibilityHandler();
        setMouseCursor (next ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
        repaint();
    }
    bool isStatusOnly() const noexcept { return statusOnly; }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool tab = false, statusOnly = false, primary = false, lead = false, fixedName = false;
    Mark mark = Mark::none;
    float largeText = 0.0f;
    presentation::Context presentationContext = presentation::defaultContext();
};

}

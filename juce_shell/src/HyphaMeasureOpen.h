#pragma once

#include "HyphaMeasureLocalFile.h"
#include "HyphaTextButton.h"
#include "HyphaUnavailableReason.h"
#include <functional>
#include <utility>

namespace hypha::measure_open
{
class SavedResultNotice final : public juce::Component
{
public:
    inline static constexpr auto savedText = "Measurement result saved locally";
    inline static constexpr auto savedAutoText = "AUTO saved as JSON and CSV";
    inline static constexpr auto openText = "Open in Kirin OS";
    inline static constexpr auto openingText = "Opening in Kirin OS";
    inline static constexpr auto fallbackText = "In Lens, go to Hypha and choose Open MEASURE result.";
    inline static constexpr auto launchFailedText = "Kirin OS did not open.";

    SavedResultNotice()
    {
        openButton.setComponentID ("measure-open-in-kirin-os");
        closeButton.setComponentID ("measure-close-saved-notice");
        openButton.setColour (juce::TextButton::textColourOffId, COL_FLORA_BR);
        closeButton.setColour (juce::TextButton::textColourOffId, COL_NORMAL);
        openButton.onClick = [this]
        {
            if (state != State::saved || ! isVisible() || ! onOpen) return;
            const auto ticket = ++request;
            if (! file.existsAsFile() || file.isSymbolicLink()) { setState (State::failed); return; }
            setState (State::opening);
            onOpen (file, ticket);
        };
        closeButton.onClick = [this] { clear(); };
        addAndMakeVisible (openButton);
        addAndMakeVisible (closeButton);
    }

    bool showForWrite (std::uint8_t result, bool automatic, const juce::File& path)
    {
        clear();
        if (result != KIRIN_MEASURE_FILE_WRITTEN || ! path.hasFileExtension (measure_file::resultExtension))
            return false;
        file = path;
        wasAuto = automatic;
        setState (State::saved);
        return true;
    }
    void complete (std::uint64_t ticket, bool accepted)
    {
        if (ticket == request && state == State::opening)
        {
            if (accepted) clear();
            else setState (State::failed);
        }
    }
    void clear()
    {
        ++request;
        file = juce::File {};
        if (state != State::hidden) setState (State::hidden);
    }
    void anchorWithin (juce::Rectangle<int> bounds)
    {
        const auto next = presentation::forEditor (juce::jmin (bounds.getWidth(), 600), bounds.getHeight());
        if (context != next)
        {
            context = next;
            openButton.setPresentationContext (context);
            closeButton.setPresentationContext (context);
        }
        anchor = bounds.reduced (12);
        place();
    }
    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (kFieldFill);
        g.fillRoundedRectangle (box, 7.f);
        g.setColour (COL_FLORA.withAlpha (0.55f));
        g.drawRoundedRectangle (box, 7.f, 1.f);

        auto text = getLocalBounds().reduced (12, 10);
        g.setColour (COL_NORMAL);
        g.setFont (labelFont (context, typography::TextRole::sectionTitle));
        text_style::drawText (g, wasAuto ? savedAutoText : savedText, text.removeFromTop (25), juce::Justification::centredLeft);
        if (state == State::failed)
        {
            g.setColour (COL_NORMAL);
            g.setFont (labelFont (context, typography::TextRole::body));
            text_style::drawText (g, launchFailedText, text.removeFromTop (19), juce::Justification::centredLeft);
            text_style::drawLines (g, fallbackText, text.removeFromTop (42), juce::Justification::centredLeft, 2);
        }
    }
    void resized() override
    {
        // Fonts are shared with nearby POST controls. The row can show both
        // labels at 300 px; the explanation wraps independently above it.
        auto row = getLocalBounds().reduced (12, 10).removeFromBottom (27);
        closeButton.setBounds (row.removeFromRight (72));
        row.removeFromRight (8);
        openButton.setBounds (row.removeFromRight (juce::jmin (172, row.getWidth())));
        openButton.setTitle (openButton.displayedText());
        closeButton.setTitle (closeButton.displayedText());
    }

    std::function<void (const juce::File&, std::uint64_t)> onOpen;

private:
    enum class State { hidden, saved, opening, failed };
    void place()
    {
        if (anchor.isEmpty()) return;
        setBounds (anchor.withSizeKeepingCentre (juce::jmin (416, anchor.getWidth()), anchor.getHeight())
                         .removeFromBottom (state == State::failed ? 137 : 80));
    }
    void setState (State next)
    {
        state = next;
        openButton.setButtonText (state == State::opening ? openingText : openText);
        hypha::unavailable::set (openButton, state == State::saved, "Save a result first.");
        openButton.setVisible (state == State::saved || state == State::opening);
        setVisible (state != State::hidden);
        place();
        resized();
        repaint();
    }
    State state = State::hidden;
    bool wasAuto = false;
    juce::File file;
    std::uint64_t request = 0;
    juce::Rectangle<int> anchor;
    presentation::Context context = presentation::defaultContext();
    hypha::HyphaTextButton openButton { openText }, closeButton { "Close" };
};
}

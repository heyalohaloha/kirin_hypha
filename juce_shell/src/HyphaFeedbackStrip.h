#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaTextStyle.h"
#include "HyphaLanguage.h"
#include "HyphaFooterNoticeFont.h"
#include "HyphaFaultNotice.h"
#include "HyphaObservatoryButton.h"
#include "HyphaTheme.h"

// At the compact sizes the footer folds into the header, whose row has no room for a sentence.
// Feedback (a toast, a persistent status) is shown there as one line over the bottom edge of the
// body, across its full width, only while it lasts. A fault code is a card at every size, framed
// and inset like the footer it sits on. It sits above the analysis pages, hides what
// is under it rather than blending with it, and a click opens the same details as the footer's
// status line does at the larger sizes.
namespace hypha
{
class FeedbackStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onClick;
    std::function<void()> onAction;

    std::function<void (fault::Id)> onDismiss, onRecovery;
    void offerRecovery (const juce::String& label)
    {
        if (recover.getButtonText() == label && recover.isVisible() == label.isNotEmpty()) return;
        recover.setButtonText (label);
        recover.setVisible (label.isNotEmpty());
        resized();
    }
    fault::Notices faults;
    fault::Id faultShown() const noexcept { return shown; }
    std::uint64_t failedSave = 0; // the result whose save failed: SAVE AGAIN is offered for it alone
    std::function<void (std::uint64_t)> onSaveAgain;
    // Offered while the panel's own Save button is there; the press names the result that failed.
    juce::String saveAgain (juce::Component& view, bool press)
    {
        auto* save = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-save-result"));
        if (save == nullptr || ! save->isVisible() || ! save->isEnabled()
            || ! faults.latest ({ fault::Id::write, fault::Operation::result })) return {};
        if (press && onSaveAgain) onSaveAgain (failedSave);
        return i18n::tr ("SAVE AGAIN");
    }
    // The APP and Reference pages tell their own failure in large letters over the same button. A card
    // would say it twice, so there only the code joins the status line. Returns what the card shows.
    fault::Id present (fault::Id reported, const juce::String& recovery, juce::String& text)
    {
        using fault::Id;
        const bool page = recovery.isNotEmpty() && faults.toldByPage (reported);
        if (reported != Id::none) text = page ? fault::copy (reported).code : fault::copy (reported).full();
        told = reported;
        presentFault (page ? Id::none : reported);
        offerRecovery (page ? juce::String() : recovery);
        return shown;
    }
    fault::Id faultReported() const noexcept { return shown != fault::Id::none ? shown : told; }
    void presentFault (fault::Id id)
    {
        if (id == shown && language == i18n::revision()) return;
        shown = id;
        language = i18n::revision();
        close.setButtonText (i18n::tr ("Close"));
        close.setVisible (id != fault::Id::none);
        resized();
        repaint();
    }

    FeedbackStrip()
    {
        setComponentID ("feedback-strip");
        setWantsKeyboardFocus (false);
        actionButton.setComponentID ("feedback-unpair");
        actionButton.onClick = [this] { if (onAction) onAction(); };
        addChildComponent (actionButton);
        close.setComponentID ("feedback-close-fault");
        close.onClick = [this]
        {
            faults.dismiss (shown);
            if (onDismiss) onDismiss (shown);
            offerRecovery ({});
            told = fault::Id::none;
            presentFault (fault::Id::none);
            setFeedback ({});
            setVisible (false);
        };
        addChildComponent (close);
        recover.setComponentID ("feedback-recovery");
        recover.setPrimary (true);
        recover.onClick = [this] { if (onRecovery) onRecovery (shown); };
        addChildComponent (recover);
    }

    void setFeedback (const juce::String& text)
    {
        const auto spoken = i18n::tr (text);
        if (feedback == text && getTitle() == spoken && getTooltip() == spoken)
            return;
        feedback = text;
        setTitle (spoken);
        setTooltip (spoken);
        repaint();
    }

    void setUnpairActionVisible (bool visible)
    {
        repairAction = false;
        actionButton.setComponentID ("feedback-unpair");
        if (! visible && ! actionButton.isVisible()) return;
        const auto label = i18n::tr ("Unpair");
        if (actionButton.isVisible() == visible && actionButton.getButtonText() == label) return;
        actionButton.setButtonText (label);
        actionButton.setVisible (visible);
        resized();
        repaint();
    }

    void setRepairActionVisible()
    {
        const auto label = i18n::tr ("Connect new PRE");
        if (repairAction && actionButton.isVisible() && actionButton.getButtonText() == label) return;
        repairAction = true;
        actionButton.setComponentID ("feedback-connect-new-pre");
        actionButton.setButtonText (label);
        actionButton.setVisible (true);
        resized(); repaint();
    }
    bool repairActionVisible() const noexcept { return repairAction && actionButton.isVisible(); }
    int actionWidth() const noexcept { return repairAction ? 118 : 72; }

    void resized() override
    {
        if (const auto wide = cardFor (getWidth()); wide.shown)
        {
            auto row = getLocalBounds().withSizeKeepingCentre (getWidth() - 2 * cardInset, buttonRow - 2);
            close.setBounds (row.removeFromRight (wide.close));
            row.removeFromRight (wide.recover > 0 ? 6 : 0);
            recover.setBounds (row.removeFromRight (wide.recover));
            actionButton.setBounds (getLocalBounds().removeFromRight (actionWidth()).reduced (2));
            return;
        }
        auto row = getLocalBounds().removeFromBottom (buttonRow).withTrimmedBottom (2);
        row.removeFromLeft (3);
        close.setBounds (row.removeFromLeft (68).reduced (2, 0));
        const auto size = recover.getButtonText() == i18n::tr ("OPEN REFERENCE") ? 206
                        : recover.getButtonText() == "Kirin OS" || recover.getButtonText() == i18n::tr ("SAVE AGAIN") ? 96 : 64;
        recover.setBounds (row.removeFromLeft (size).reduced (2, 0));
        actionButton.setBounds (getLocalBounds().removeFromRight (actionWidth()).reduced (2));
    }

    void setPresentationContext (presentation::Context next) noexcept
    {
        context = next;
        close.setPresentationContext (next);
        recover.setPresentationContext (next);
        repaint();
    }

    const juce::String& text() const noexcept { return feedback; }

    juce::Rectangle<int> boundsFor (juce::Rectangle<int> room) const
    {
        if (shown != fault::Id::none)
        {
            if (const auto wide = cardFor (room.getWidth()); wide.shown)
                return room.withTop (room.getBottom() - wide.height);
            const fault::Layout layout (shown, context, juce::jmax (1, room.getWidth() - 12));
            return room.withTop (room.getBottom() - layout.first - layout.next - juce::jmax (buttonRow, layout.code) - 3);
        }
        if (!footer_notice_font::needsTwoLineNotice (feedback)) return room;
        const auto width = juce::jmax (1, room.getWidth() - 12 - (actionButton.isVisible() ? actionWidth() : 0));
        const auto height = footer_notice_font::wrappedHeight (context, feedback, width) + 2;
        return room.withTop (juce::jmin (room.getY(), room.getBottom() - height));
    }

    // Where a pane ends so that its buttons stay above the card; the footer top when there is none.
    int clearOfCard (int footerTop, juce::Rectangle<int> footer) const
    {
        return shown == fault::Id::none || footerTop < 0 ? footerTop : footerTop - boundsFor (footer).getHeight() - 2;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        const bool card = shown != fault::Id::none; // opaque, framed like the footer
        g.setColour (BG.withAlpha (card ? 1.0f : 0.94f));
        if (card) g.fillRoundedRectangle (area, 4.0f);
        else g.fillRect (area);
        g.setColour (COL_MUTED.withAlpha (0.36f));
        if (card) g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.0f);
        else g.fillRect (area.withHeight (1.0f));
        g.setColour (COL_NORMAL);
        auto room = getLocalBounds().reduced (6, 0);
        if (shown != fault::Id::none)
        {
            if (const auto wide = cardFor (getWidth()); wide.shown)
            {
                const fault::Layout layout (shown, context, wide.text);
                auto words = getLocalBounds().withTrimmedLeft (cardInset).withWidth (wide.text)
                                 .withSizeKeepingCentre (wide.text, layout.first + layout.next);
                g.setFont (labelFont (layout.body, layout.body.getHeight()));
                text_style::drawLines (g, layout.words.first, words.removeFromTop (layout.first), juce::Justification::centredLeft, 6);
                text_style::drawLines (g, layout.words.next, words, juce::Justification::centredLeft, 6);
                g.setColour (COL_TEXT_SECONDARY);
                g.setFont (labelFont (layout.legend, layout.legend.getHeight()));
                const auto edge = (recover.isVisible() ? recover : close).getX() - cardGap;
                text_style::drawText (g, layout.words.code, getLocalBounds().withRight (edge).withLeft (edge - wide.code)
                                                                .withSizeKeepingCentre (wide.code, layout.code), juce::Justification::centredRight);
                return;
            }
            const int buttonEdge = (recover.isVisible() ? recover : close).getRight() + 4;
            fault::Layout (shown, context, room.getWidth()).draw (g, room.withTrimmedTop (2), buttonEdge);
            return;
        }
        if (actionButton.isVisible()) room.removeFromRight (actionWidth());
        footer_notice_font::draw (g, context, feedback, room);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (onClick && event.mouseWasClicked() && isEnabled())
            onClick();
    }

private:
    // Where the card is wide enough, what happened and what to do stay at the left and the code and
    // the buttons at the right, in one row. Otherwise the buttons get a row of their own.
    struct Card { bool shown = false; int text = 0, code = 0, recover = 0, close = 0, height = 0; };
    Card cardFor (int width) const
    {
        if (shown == fault::Id::none || width < 560) return {};
        const auto button = [this] (const juce::String& label) {
            return juce::jmax (60, juce::roundToInt (std::ceil (text_style::shownWidth (
                labelFont (context, typography::TextRole::action), label))) + 24);
        };
        Card card;
        card.close = button (close.getButtonText());
        card.recover = recover.isVisible() ? button (recover.getButtonText()) : 0;
        const auto legend = fault::Layout (shown, context, width).legend;
        card.code = juce::roundToInt (std::ceil (text_style::shownWidth (legend, fault::copy (shown).code))) + 2;
        card.text = width - 2 * cardInset - card.close - (card.recover > 0 ? card.recover + 6 : 0) - card.code - 2 * cardGap;
        if (card.text < 200) return {};
        const fault::Layout layout (shown, context, card.text);
        card.height = juce::jmax (buttonRow, layout.first + layout.next) + 10;
        card.shown = true;
        return card;
    }
    static constexpr int cardInset = 10, cardGap = 14;
    fault::Id shown = fault::Id::none, told = fault::Id::none;
    decltype (i18n::revision()) language {};
    static constexpr int buttonRow = 28; // 26 px buttons, as tall as the footer's
    observatory::Button close { {}, false }, recover { {}, false };
    bool repairAction = false;
    juce::String feedback;
    juce::TextButton actionButton;
    presentation::Context context = presentation::defaultContext();
};
}

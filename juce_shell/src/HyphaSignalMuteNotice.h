#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "HyphaLanguage.h"
#include "HyphaObservatoryView.h"
#include "HyphaTextStyle.h"
#include "measure/MeasureLayout.h"
#include "measure/MeasureReleaseHint.h"

namespace hypha
{
// The one press that returns POST while a stopped measurement keeps it muted.
// A child of the editor itself, so every screen (LEVEL, MEASURE, REFERENCE, VU)
// shows it. It appears only after the mute has lasted, never between two takes.
class SignalMuteNotice final : public juce::TextButton, private juce::Timer
{
public:
    static constexpr const char* returningText = "Returning to normal output";
    std::function<void (const juce::String&)> onRefused; // 戻せなかった時の理由（押した操作の断り）
    template <typename Processor>
    void attach (juce::Component& editor, Processor& processor, bool post, observatory::View& shown)
    {
        if (! post) return;
        view = &shown;
        waiting = [&processor] { return processor.signalMuteWaiting(); };
        playRestores = [&processor] { return processor.signalMuteEndsOnPlay(); };
        outputMuted = [&processor] { return processor.signalOutputMuted(); };
        // A Start pressed now is refused with this reason, not as a bad request.
        shown.signalStillMuted = waiting;
        onClick = [this, &processor]
        {
            const bool accepted = processor.releaseSignalMute();
            const auto* said = answer (accepted, processor.signalProductReleaseHint());
            if (juce::String (said) != returningText && onRefused) onRefused (i18n::tr (said));
            else if (view->onActionNotice) view->onActionNotice (i18n::tr (said));
        };
        editor.addChildComponent (this);
        setColour (juce::TextButton::buttonColourId, juce::Colour { 0xff17120f });
        setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        startTimerHz (10);
    }

    // What to say to a press, made here or in MENU. An accepted one returns the output in the
    // next blocks, and the same press once more has nothing left to do. One that is refused
    // for a reason of its own says that reason, and no return is announced any more.
    const char* answer (bool accepted, const char* why) noexcept
    {
        pressed = accepted || (pressed && ! measure_face::namesReleaseReason (why));
        return pressed ? returningText : why;
    }

    // Where no text and no button lies (seen at 900x600 and 1440x960): the empty
    // part of the graph; on the VU face the header between the name and PAIR. On
    // MEASURE it takes the place of the AUTO heading that says the same; else
    // beside the heading lines, else in the button row left of the mode tabs, in
    // short words if need be. Laid out as at 900 wide and enlarged with the
    // editor. Looked at again only when what is on screen changes.
    void place()
    {
        const auto heading = view->setMuteNoticeShown (true);
        const auto now = screenState() + heading.toString();
        if (now != placedFor)
        {
            placedFor = now;
            choose (heading);
        }
        setButtonText (placedText);
        setTitle (text);
        setTooltip (text + "\n" + i18n::tr ("Output fades back in over 20 ms. Lower the monitor level first."));
    }

private:
    void timerCallback() override
    {
        // The press only returned the output. Say so, and that nothing was started.
        if (pressed && ! outputMuted())
        {
            pressed = false;
            if (view->onActionNotice)
                view->onActionNotice (i18n::tr ("Output restored. To measure, press Start again."));
        }
        ticks = waiting() ? juce::jmin (ticks + 1, shownAfter) : 0;
        const bool show = ticks == shownAfter;
        if (show)
        {
            text = i18n::tr (playRestores() ? "POST is muted: play for 4 s to restore"
                                            : "POST is muted (press to restore now)");
            place();
            if (! isVisible()) toFront (false);
        }
        else if (view != nullptr)
            view->setMuteNoticeShown (false);
        setVisible (show);
    }
    juce::String screenState() const
    {
        const auto body = view->bodyBounds();
        juce::String state;
        state << text << getParentComponent()->getWidth() << "x" << getParentComponent()->getHeight()
              << " " << int (view->domain()) << int (view->hybridVuVisible()) << " " << body.toString();
        if (view->domain() != observatory::Domain::measure) return state;
        for (auto* child : view->getChildren())
            if (child->isVisible()) state << ";" << child->getBounds().toString();
        return state + view->measureHeadingKey();
    }
    void choose (juce::Rectangle<int> heading)
    {
        const auto scale = juce::jmax (1.0f, (float) getParentComponent()->getWidth() / 900.0f);
        const auto w = (float) getParentComponent()->getWidth() / scale;
        const auto h = (float) getParentComponent()->getHeight() / scale;
        const auto twoLines = juce::Point<int> (juce::roundToInt (w * 0.34f), juce::roundToInt (juce::jmax (44.0f, h * 0.073f)));
        setTransform (juce::AffineTransform::scale (scale));
        // The narrow form breaks before the parenthesis; left to itself it squeezes one line.
        const auto open = juce::String::fromUTF8 ("\xef\xbc\x88"); // full-width "("
        const auto broken = text.replace (" (", "\n(").replace (open, "\n" + open);
        placedText = text;
        if (view->hybridVuVisible())
        {
            placedText = broken;
            return setBounds (juce::roundToInt (w * 0.225f), juce::roundToInt (h * 0.030f), twoLines.x, twoLines.y);
        }
        if (view->domain() == observatory::Domain::measure)
        {
            if (! heading.isEmpty())
                return setBounds (heading.reduced (8, 3).withWidth (juce::jmin (heading.getWidth() - 16, widthFor (text) + 24)));
            const auto panel = measure_face::MeasureLayout::content (view->bodyBounds());
            const juce::Rectangle<int> beside (panel.getRight() - 8 - twoLines.x, panel.getY() + 6, twoLines.x, twoLines.y);
            if (panel.contains (beside.expanded (3)) && empty (beside.expanded (3)))
            {
                placedText = broken;
                return setBounds (beside);
            }
            if (const auto line = inButtonRow (text); ! line.isEmpty()) return setBounds (line);
            const auto brief = i18n::tr ("POST muted (press to restore)"); // title and tooltip keep the sentence
            if (const auto line = inButtonRow (brief); ! line.isEmpty())
            {
                placedText = brief;
                return setBounds (line);
            }
            // The footer's status line says the same; the button stands there, above its buttons.
            const auto footer = view->footerBounds().reduced (8, 0);
            if (footer.getHeight() < 2 * rowHeight) // one row: beside its buttons, on the status words
            {
                auto free = footer.withSizeKeepingCentre (footer.getWidth(), juce::jmin (rowHeight, footer.getHeight()));
                for (auto* child : view->getChildren())
                    if (child->isVisible() && footer.contains (child->getBounds().getCentre()))
                        free.setRight (juce::jmin (free.getRight(), child->getX() - 6));
                for (const auto& words : { text, brief })
                    if (widthFor (words) <= free.getWidth())
                    {
                        placedText = words;
                        return setBounds (free.withWidth (widthFor (words)));
                    }
            }
            const auto room = footer.withTrimmedTop (2).withHeight (juce::jmin (rowHeight, footer.getHeight() / 2));
            placedText = widthFor (text) <= room.getWidth() ? text : brief;
            return setBounds (room);
        }
        const auto width = juce::jmax (w * 0.6f, juce::jmin (280.0f, w - 16.0f));
        setBounds (juce::Rectangle<float> ((w - width) * 0.5f, h * 0.73f, width, 40.0f).toNearestInt());
    }
    // One line at the usual size in the widest free stretch of the button row
    // above the panel; empty when it does not fit there.
    juce::Rectangle<int> inButtonRow (const juce::String& words) const
    {
        constexpr int height = rowHeight, gap = 6;
        const auto row = view->bodyBounds().reduced (8).removeFromTop (26);
        const int need = widthFor (words);
        std::vector<juce::Range<int>> taken;
        const auto take = [&] (juce::Rectangle<int> r)
        {
            if (r.intersects (row)) taken.push_back ({ r.getX(), r.getRight() });
        };
        for (auto* child : view->getChildren())
            if (child->isVisible()) take (child->getBounds());
        {
            // Words the view itself paints in this row, such as a short reason.
            juce::Image page (juce::Image::ARGB, view->getWidth(), view->getHeight(), true);
            juce::Graphics g (page);
            const text_style::ShownTextLog log;
            static_cast<juce::Component&> (*view).paint (g);
            for (const auto& area : log.areas()) take (area.getSmallestIntegerContainer());
        }
        taken.push_back ({ row.getRight(), row.getRight() });
        std::sort (taken.begin(), taken.end(), [] (auto a, auto b) { return a.getStart() < b.getStart(); });
        juce::Range<int> free;
        int from = row.getX();
        for (const auto used : taken)
        {
            if (used.getStart() - from > free.getLength()) free = { from, used.getStart() };
            from = juce::jmax (from, used.getEnd());
        }
        if (free.getLength() < need + 2 * gap) return {};
        return { free.getStart() + (free.getLength() - need) / 2, row.getCentreY() - height / 2, need, height };
    }
    // The button keeps about its height to either side of its words.
    int widthFor (const juce::String& words) const
    {
        const auto font = getLookAndFeel().getTextButtonFont (const_cast<SignalMuteNotice&> (*this), rowHeight);
        return juce::roundToInt (std::ceil (text_style::shownWidth (font, words))) + rowHeight;
    }
    // True when the view draws nothing there but its plain panel: the painted
    // pixels answer for every heading, language and size.
    bool empty (juce::Rectangle<int> area) const
    {
        const auto image = view->createComponentSnapshot (area, true, 1.0f);
        const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);
        const auto plain = pixels.getPixelColour (0, 0);
        for (int y = 0; y < pixels.height; ++y)
            for (int x = 0; x < pixels.width; ++x)
                if (pixels.getPixelColour (x, y) != plain) return false;
        return true;
    }
    static constexpr int shownAfter = 15, rowHeight = 28; // 15 ticks: 1.5 s
    std::function<bool()> waiting, playRestores, outputMuted;
    observatory::View* view {};
    juce::String text, placedText, placedFor;
    int ticks {};
    bool pressed {}; // the output was asked back here and has not returned yet
};
}

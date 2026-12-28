#pragma once
// "View results": what a finished measurement holds, read on the same screen.
// It only shows values and conditions the screen already received; nothing is measured here.
#include "MeasureLayout.h"
#include "SignalAnswer.h"
#include "../HyphaObservatoryButton.h"
#include "../HyphaTextStyle.h"
#include "kirin_hypha_measure_display_ffi.h"
#include <functional>
#include <vector>

namespace hypha::measure_face
{
struct ResultSheetData
{
    // One cell: a heading or note. Two: a name and its value. More: a table row.
    enum class Kind { heading, pair, columns, row, note };
    struct Line { Kind kind; juce::StringArray cells; };
    juce::String title;
    std::vector<Line> lines;
    void add (Kind kind, juce::StringArray cells) { lines.push_back ({ kind, std::move (cells) }); }
};
// Display-only copy of one result, kept until the next measurement of that kind replaces it.
struct ResultRecord
{
    bool present {};
    bool earlierPair {};        // set at the press: POST's PRE is no longer the one measured
    bool saveable {};           // set at the press: a file of this reading can be saved now
    bool reread {};             // Save result found the listed reading gone: these values are newer
    juce::String nextButton, nextWhy; // set at the press: the AUTO button as it is now,
    bool nextReady {};                // and why it cannot be pressed
    bool nextOpensPlan {};            // SIGNAL's result figure: that button leads to the plan first
    std::uint64_t key {};       // SOUND token, AUTO run, SIGNAL take
    std::uint64_t revision {};
    juce::StringArray context;  // date, DAW, format, rate, buffer (as far as known)
    juce::StringArray pair;     // POST, PRE, PRE id, project, connection generation
    juce::String status;        // the screen's own completion words
    KirinMeasureSoundView sound {};
    AutoSnapshot automatic;
    SignalSnapshot signal;
};
ResultSheetData soundResultSheet (const ResultRecord&);
ResultSheetData autoResultSheet (const ResultRecord&);
ResultSheetData signalResultSheet (const ResultRecord&);

// A number and its unit wrap as one word: "20.00 kHz" is not split.
inline juce::String boundUnits (const juce::String& text)
{
    auto out = text;
    for (int at = text.indexOfChar (' '); at > 0; at = text.indexOfChar (at + 1, ' '))
        for (const auto* unit : { "kHz", "Hz", "dBFS", "dBTP", "dBc", "dB", "LUFS", "LU", "ms", "samples", "%" })
            if (juce::CharacterFunctions::isDigit (text[at - 1]) && text.substring (at + 1).startsWith (unit))
            { out = out.replaceSection (at, 1, juce::String::charToString (0x00a0)); break; }
    return out;
}

class ResultSheet final : public juce::Component
{
public:
    std::function<void()> onClose, onSave;
    ResultSheet()
    {
        setComponentID ("measure-results-sheet");
        setWantsKeyboardFocus (true);
        close.setComponentID ("measure-results-close");
        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (close);
        save.setComponentID ("measure-results-save");
        save.setPrimary (true);
        save.onClick = [this] { if (onSave) onSave(); };
        addChildComponent (save);
        port.setViewedComponent (&body, false);
        port.setScrollBarsShown (true, false);
        port.setScrollBarThickness (10);
        port.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, COL_MUTED);
        addAndMakeVisible (port);
    }
    // `canSave`: a file of this reading can be saved now; the usual Save result then stands by Close.
    void show (ResultSheetData next, presentation::Context context, bool canSave, bool keepPlace = false)
    {
        const auto place = keepPlace ? port.getViewPosition() : juce::Point<int>();
        body.data = std::move (next);
        body.context = context;
        close.setPresentationContext (context);
        save.setPresentationContext (context);
        save.setVisible (canSave);
        setTitle (body.data.title);
        resized();
        port.setViewPosition (place);
        repaint();
    }
    const ResultSheetData& data() const noexcept { return body.data; }
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey || ! onClose) return false;
        onClose();
        return true;
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 6);
        auto head = area.removeFromTop (26);
        close.setBounds (head.removeFromRight (105));
        head.removeFromRight (6);
        save.setBounds (head.removeFromRight (132));
        area.removeFromTop (4);
        port.setBounds (area);
        body.setSize (juce::jmax (1, area.getWidth() - port.getScrollBarThickness()), 1);
        body.setSize (body.getWidth(), juce::jmax (1, body.arrange (nullptr)));
    }
    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        g.setColour (juce::Colour { 0xff201e1b });
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (juce::Colour { 0xff756c5c });
        g.drawRoundedRectangle (box.reduced (0.5f), 5.0f, 1.0f);
        g.setColour (juce::Colour { 0xffedcf96 });
        g.setFont (labelFont (body.context, typography::TextRole::sectionTitle, typography::Composition::visualization));
        text_style::drawText (g, body.data.title, getLocalBounds().reduced (16, 6).removeFromTop (26)
                                  .withTrimmedRight (save.isVisible() ? 250 : 112),
                              juce::Justification::centredLeft, true);
    }
    // The height every line needs at this width; a cell wraps, nothing is cut.
    int contentHeight() const noexcept { return body.getHeight(); }
    std::vector<int> rowHeights() const // one for each line with cells, as laid out
    { std::vector<int> heights; body.arrange (nullptr, &heights); return heights; }
    std::vector<int> rowBottoms() const // the same lines: where each ends, below the top of the list
    { std::vector<int> ends; body.arrange (nullptr, nullptr, &ends); return ends; }
    int firstScreenHeight() const { return port.getMaximumVisibleHeight(); }

private:
    struct Body final : juce::Component
    {
        ResultSheetData data;
        presentation::Context context = presentation::defaultContext();
        void paint (juce::Graphics& g) override { arrange (&g); }
        int arrange (juce::Graphics* g, std::vector<int>* heights = nullptr, std::vector<int>* ends = nullptr) const
        {
            using Kind = ResultSheetData::Kind;
            const auto role = labelFont (context, typography::TextRole::status, typography::Composition::visualization);
            // A Japanese list is one face: figures without kana were smaller than the lines beside them.
            const bool japanese = i18n::current() == i18n::Language::japanese;
            const auto font = japanese ? nativeTextFontLike (role) : labelFont (role, role.getHeight()); // the face that paints
            const auto width = getWidth() - 16;
            int y = 2;
            for (const auto& line : data.lines)
            {
                const auto count = line.cells.size();
                if (count == 0) continue;
                std::vector<int> widths (std::size_t (count), width / count);
                if (line.kind == Kind::pair && count == 2) widths = { width * 28 / 100, width - width * 28 / 100 };
                if (count == 5) // the first column holds the axis' name: "Seconds before end" on one line
                    widths = { width * 22 / 100, width * 39 / 200, width * 39 / 200, width * 39 / 200, width * 39 / 200 };
                if (line.kind == Kind::heading) y += 8;
                int height = int (std::ceil (font.getHeight())) + 4;
                for (int i = 0; i < count; ++i)
                    height = juce::jmax (height, 4 + int (std::ceil (text_style::shownWrappedHeight (
                        boundUnits (line.cells[i]), font, juce::jmax (1, widths[std::size_t (i)] - 8)))));
                if (heights != nullptr) heights->push_back (height);
                if (ends != nullptr) ends->push_back (y + height);
                if (g != nullptr)
                {
                    int x = 8;
                    for (int i = 0; i < count; ++i)
                    {
                        const bool quiet = line.kind == Kind::columns || line.kind == Kind::note
                                        || (line.kind == Kind::pair && i == 0);
                        g->setColour (juce::Colour { line.kind == Kind::heading ? 0xffedcf96u : quiet ? 0xffb1a590u : 0xffeee5d6u });
                        if (japanese) g->setFont (nativeTextFontLike (role));
                        else g->setFont (labelFont (role, role.getHeight()));
                        // Top aligned: a cell that wraps must not push its neighbours off the first line.
                        text_style::drawLines (*g, boundUnits (line.cells[i]), { x, y + 2, widths[std::size_t (i)] - 8, height - 2 },
                                               juce::Justification::topLeft, 8);
                        x += widths[std::size_t (i)];
                    }
                    if (line.kind == Kind::heading || line.kind == Kind::columns)
                    {
                        g->setColour (juce::Colour { 0xff453c30 });
                        g->drawHorizontalLine (y + height, 8.0f, float (8 + width));
                    }
                }
                y += height + 2;
            }
            return y + 4;
        }
    };
    hypha::observatory::Button close { "Close", true }, save { "Save result", true };
    juce::Viewport port;
    Body body;
};
}

#pragma once
#include "../src/HyphaTooltipLookAndFeel.h"
// 2026-12-27：300% 以上の説明の行は、足りなければ下端を固定して上へ広げ、全部の語を出す。「…」で切らない。
// ObservatoryHelpLineCheck.h の中から読む（HelpLineTexts・addPointedHelps などはそちら）。PRE と POST、
// LEVEL・TIME・FREQ・SPACE・MEASURE・REFERENCE、日英、300%・375%・450%・600% の説明を本物の行に描いて照らす。
namespace hypha::tests::editor_product
{
struct HelpLineFit
{
    int checked = 0, cut = 0, mostLines = 0, wrapped = 0;
    juce::String failures;
};

inline void checkHistoryHelpControls (KirinHyphaEditor& editor, observatory::View& view, const juce::File& previews)
{
    auto* bar = dynamic_cast<HelpLineBar*> (find (editor, "help-line"));
    require (bar != nullptr, "history has a help bar");
    observatory::LiveCompareFooter entries;
    entries.entrySupported = entries.entryEnabled = entries.blindAvailable = true;
    view.setLiveCompareFooter (entries);
    view.setLocalBlindEntryEnabled (true);
    view.setFeedback ({});
    view.setTarget (observatory::ObservationTarget::absolute);
    KirinMeterHistoryEntry sample {};
    sample.last_observed_frames = 4800;
    view.setHistory ({ sample });
    const auto first = editor.createComponentSnapshot (editor.getLocalBounds());
    const auto before = editor.createComponentSnapshot (editor.getLocalBounds());
    const auto history = view.levelHistoryBoundsForTest();
    require (! history.isEmpty(), "LEVEL history is present");
    const auto line = editor.helpLineAt (editor.getLocalPoint (&view, history.getCentre()));
    require (line.wholeRow && line.text.contains ("LIVE resumes scrolling"), "pointer selects the whole history explanation");
    const auto footer = view.footerBounds();
    bar->showAboveControls (line.text, footer, view.footerMenuSizeStart(), view.presentationContext(), line.mark);
    require (bar->isVisible() && bar->getBottom() <= footer.getY() && bar->getY() >= 0,
             "the help panel clears the action row");
    {
        // SIGNAL keeps two free lines over its controls: a short help stays there, a longer one grows up from there.
        const auto tall = footer.withTop (footer.getY() - 40);
        HelpLineBar free;
        free.showAboveControls ("SIGNAL", tall, view.footerMenuSizeStart(), view.presentationContext(), {}, true);
        require (free.getBottom() == footer.getY() && free.getY() == tall.getY(), "a short help takes the free row and hides no setting");
        free.showAboveControls ("SIGNAL", tall, view.footerMenuSizeStart(), view.presentationContext(), {}, false);
        require (free.getBottom() == tall.getY(), "a row that says something now is not covered");
    }
    text_style::ShownTextLog log;
    require (bar->createComponentSnapshot (bar->getLocalBounds()).isValid(), "history explanation paints");
    const auto letters = [] (const juce::String& text) { return text.removeCharacters (" \r\n"); };
    require (letters (log.texts().joinIntoString ({})).endsWith (letters (text_style::shownText (line.text))),
             "all words of the pointed history help are visible");
    std::cout << "LEVEL history help 900: " << bar->getWidth() << " px, " << log.texts().size() << " rows\n";
    const auto after = editor.createComponentSnapshot (editor.getLocalBounds());
    for (const auto* id : { "observatory-live-compare", "observatory-local-blind", "observatory-candidate-compare" })
    {
        auto* button = dynamic_cast<juce::Button*> (view.findChildWithID (id));
        require (button != nullptr && button->isVisible() && button->isEnabled()
                 && ! button->getBounds().isEmpty() && ! bar->getBounds().intersects (button->getBounds())
                 && editor.getComponentAt (editor.getLocalPoint (&view, button->getBounds().getCentre())) == button,
                 "history help leaves every comparison action visible and reachable");
        const auto region = editor.getLocalArea (button, button->getLocalBounds());
        if (! sameHelpPixels (before.getClippedImage (region), after.getClippedImage (region)))
            std::cerr << "history help: " << id << " at " << region.toString() << " bar " << bar->getBounds().toString()
                      << " footer now " << view.footerBounds().toString() << " was " << footer.toString()
                      << " feedback '" << view.feedback() << "' state " << int (button->getState()) << " focus "
                      << button->hasKeyboardFocus (true) << " text '" << button->getButtonText() << "' alpha " << button->getAlpha()
                      << " first==before " << sameHelpPixels (first.getClippedImage (region), before.getClippedImage (region))
                      << " first==after " << sameHelpPixels (first.getClippedImage (region), after.getClippedImage (region)) << " px "
                      << [&] { int n = 0, low = 999, high = -1; for (int y = 0; y < region.getHeight(); ++y) for (int x = 0; x < region.getWidth(); ++x)
                             if (before.getPixelAt (region.getX() + x, region.getY() + y) != after.getPixelAt (region.getX() + x, region.getY() + y))
                             { ++n; low = juce::jmin (low, x); high = juce::jmax (high, x); }
                             return juce::String (n) + " x " + juce::String (low) + "-" + juce::String (high); }() << "\n";
        require (! region.isEmpty() && before.getBounds().contains (region)
                 && sameHelpPixels (before.getClippedImage (region), after.getClippedImage (region)),
                 "history help does not change the painted controls");
    }
    if (previews != juce::File())
    {
        const auto file = i18n::current() == i18n::Language::japanese ? "help-history-ja-900.png" : "help-history-en-900.png";
        auto out = previews.getChildFile (file).createOutputStream();
        require (out && out->setPosition (0) && out->truncate().wasOk()
                 && juce::PNGImageFormat().writeImageToStream (after, *out), "history explanation preview");
    }
    bar->show ({}, {}, {}, view.presentationContext());
    // Check the same complete explanation with the tooltip's own type and padding.
    TooltipLookAndFeel look;
    const auto text = text_style::shownText (line.text);
    const auto context = presentation::forOutput (450, 300, presentation::OutputTarget::tooltip);
    juce::AttributedString attributed;
    attributed.setJustification (juce::Justification::centred);
    attributed.append (text, requiresJapaneseGlyphs (text) ? nativeTextFont (context, typography::TextRole::tooltip)
                                                            : labelFont (context, typography::TextRole::tooltip), COL_NORMAL);
    for (int width : { 300, 375, 450, 600 })
    {
        const juce::Rectangle<int> window (0, 0, width, width * 2 / 3);
        const auto bubble = look.getTooltipBounds (text, window.getCentre(), window);
        const auto room = bubble.reduced (7, 4);
        juce::TextLayout whole;
        whole.createLayoutWithBalancedLineLengths (attributed, float (room.getWidth()));
        std::cout << "LEVEL history help " << width << ": " << whole.getWidth() << " of "
                  << room.getWidth() << " px, height " << whole.getHeight() << " of " << room.getHeight() << '\n';
        require (window.contains (bubble) && whole.getWidth() <= room.getWidth() && whole.getHeight() <= room.getHeight(),
                 "history help fits the compact tooltip in full");
    }
    view.setHistory ({});
    view.setLocalBlindEntryEnabled (false);
    view.setLiveCompareFooter ({});
}

// Draws `text` in the shipping bar over `area` and reads back what was painted.
inline void checkWholeHelp (HelpLineBar& bar, const juce::String& text, juce::Rectangle<int> area,
                            juce::Rectangle<int> footer, const presentation::Context& context, HelpLineFit& fit)
{
    bar.show (text, area, footer, context);
    juce::StringArray painted;
    bool inside = true;
    {
        text_style::ShownTextLog log;
        bar.createComponentSnapshot (bar.getLocalBounds());
        painted = log.texts();
        for (std::size_t index = 0; index < log.areas().size(); ++index)
        {
            inside = inside && bar.getLocalBounds().toFloat().contains (log.areas()[index]);
            for (std::size_t other = index + 1; other < log.areas().size(); ++other)
                inside = inside && ! log.areas()[index].intersects (log.areas()[other]);
        }
    }
    const auto letters = [] (const juce::String& value) { return value.removeCharacters (" \r\n"); };
    const auto whole = letters (text_style::shownText (text));
    const int lines = painted.size();
    const bool complete = letters (painted.joinIntoString ({})) == whole;
    ++fit.checked;
    fit.mostLines = juce::jmax (fit.mostLines, lines);
    if (lines > 1) ++fit.wrapped;
    // The bottom edge and the sides stay: it grows upward only, never over MENU, size or a button.
    const bool placed = bar.getY() >= 0 && bar.getBottom() == area.getBottom()
        && bar.getX() == area.getX() && bar.getRight() == area.getRight();
    if (! complete || ! inside || ! placed || lines > 3)
    {
        ++fit.cut;
        fit.failures << "\n  " << context.logicalWidth << "x" << context.logicalHeight << " " << area.getWidth()
                     << " px, " << lines << " lines" << (complete ? "" : " CUT") << (inside ? "" : " OVERLAP")
                     << (placed ? "" : " MOVED") << " [" << text << "]";
    }
    bar.show ({}, {}, {}, context);
}

// A fault card stands just above the footer: help of any length stands on it and never touches it.
inline void checkHelpClearsCard (HelpLineBar& bar, const juce::String& text, juce::Rectangle<int> area,
                                 juce::Rectangle<int> footer, const presentation::Context& context)
{
    bar.show (text, area, footer, context);
    const auto without = bar.getBounds();
    const juce::Rectangle<int> card (footer.getX(), footer.getY() - 2 - 48, footer.getWidth(), 48);
    bar.keepClear = card;
    bar.show (text, area, footer, context);
    require (bar.isVisible() && ! bar.getBounds().intersects (card) && bar.getY() >= 0,
             "help never covers the fault card");
    require (without.intersects (card) ? bar.getBottom() == card.getY() : bar.getBounds() == without,
             "help moves only as far as the card needs");
    bar.keepClear = {};
    bar.show (text, area, footer, context);
    require (bar.getBounds() == without, "without a card the help stays where it was");
    bar.show ({}, {}, {}, context);
}

inline void verifyWholeHelpEverywhere (const juce::File& previews)
{
    using observatory::Domain;
    using Page = analysis_navigation::Page;
    struct Shown { Domain domain; Page page; };
    const Shown pages[] { { Domain::level, Page::meters }, { Domain::time, Page::meters }, { Domain::time, Page::run },
                          { Domain::time, Page::attack }, { Domain::time, Page::perceptual }, { Domain::time, Page::absolute },
                          { Domain::frequency, Page::spectrum }, { Domain::space, Page::meters },
                          { Domain::measure, Page::meters } };
    HelpLineFit fit;
    for (const auto role : { Processor::Role::Pre, Processor::Role::Post })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto owner = std::make_unique<Processor> (role);
        auto& processor = *owner;
        hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
        std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorIfNeeded());
        auto* editor = dynamic_cast<KirinHyphaEditor*> (base.get());
        auto* view = editor != nullptr ? component<observatory::View> (*editor) : nullptr;
        require (editor != nullptr && view != nullptr, "the shipping editor opens for the whole-help sweep");
        editor->setVisible (true);
        for (const auto width : { 900, 1125, 1350, 1800 })
            for (const auto language : { i18n::Language::english, i18n::Language::japanese })
            {
                const i18n::ScopedLanguage inLanguage (language);
                editor->setSize (width, width * 2 / 3);
                (editor->*privateMember (SyncLanguage {})) (true);
                if (width == 900 && role == Processor::Role::Post)
                {
                    view->onDomainChange (Domain::level);
                    checkHistoryHelpControls (*editor, *view, previews);
                }
                HelpLineTexts texts;
                for (const auto& shown : pages)
                {
                    view->onDomainChange (shown.domain);
                    if (shown.page != Page::meters)
                        (editor->*helpLineMember (HelpLinePage {})) (shown.page);
                    addPointedHelps (*editor, texts, 8 * width / 900);
                    addPairedFooterHelps (*view, texts);
                }
               #if ! KIRIN_HYPHA_PRE_DISPLAY
                if (role == Processor::Role::Post)
                {
                    view->onDomainChange (Domain::reference);
                    if (auto* panel = component<reference_ui::Component> (*editor))
                        withReferenceShown (*editor, *panel, [&]
                        {
                            const auto saved = panel->state();
                            auto page = checkPageState();
                            for (const int slot : { page.comparisonSlot, 1 })
                            {
                                page.comparisonSlot = slot;
                                panel->setState (page);
                                addPointedHelps (*editor, texts, 8 * width / 900);
                            }
                            panel->setState (saved);
                        });
                }
               #endif
                addHelpsBeyondPointing (texts);
                view->onDomainChange (Domain::space);
                auto* bar = dynamic_cast<HelpLineBar*> (find (*editor, "help-line"));
                require (bar != nullptr, "the help line bar exists");
                const auto context = view->presentationContext();
                const auto footer = view->footerBounds();
                const auto row = help_line::aboveFooter (footer.withRight (juce::jmin (footer.getRight(), view->footerMenuSizeStart())), footer);
                require (row.getBottom() <= footer.getY(), "whole-row help leaves the footer controls visible");
                // The narrowest status: idle, recording (STOP) and listening take different buttons.
                auto status = footer.withWidth (helpLineWidths (*view).second + 16);
                view->setRecordActive (true);
                status.setWidth (juce::jmin (status.getWidth(), helpLineWidths (*view).second + 16));
                view->setRecordActive (false);
                observatory::LiveCompareFooter listening; listening.active = true;
                view->setLiveCompareFooter (listening);
                status.setWidth (juce::jmin (status.getWidth(), helpLineWidths (*view).second + 16));
                view->setLiveCompareFooter ({});
                for (const auto& text : texts.row) checkWholeHelp (*bar, text, row, footer, context, fit);
                for (const auto& text : texts.footer) checkWholeHelp (*bar, text, status, footer, context, fit);
                for (const auto& text : texts.row) checkHelpClearsCard (*bar, text, row, footer, context);
                for (const auto& text : texts.footer) checkHelpClearsCard (*bar, text, status, footer, context);
            }
        processor.editorBeingDeleted (editor);
        base.reset();
        processor.releaseResources();
    }
    std::cout << "Help line whole text: " << fit.checked << " drawn (PRE/POST, en/ja, 300-600%), " << fit.wrapped
              << " over one line, at most " << fit.mostLines << " lines, " << fit.cut << " cut or misplaced" << std::endl;
    if (fit.cut > 0) std::cerr << "Help line cut:" << fit.failures << std::endl;
    require (fit.cut == 0 && fit.checked > 0, "every help shows every word in at most three lines, upward from the footer");
}
}

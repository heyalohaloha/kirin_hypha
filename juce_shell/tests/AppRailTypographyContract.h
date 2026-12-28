#pragma once
#include <iostream>

namespace hypha::reference_ui
{
struct AppButtonTypographyAudit
{
    // DAW と APP の名前が釦の真ん中にあり、一言が名前とも下の枠とも重ならない事。
    static bool namesCentred (const AppEntry& row)
    {
        for (int side : { 0, 1 })
        {
            const auto& button = side == 0 ? row.daw : row.app;
            const auto& caption = row.railText[static_cast<std::size_t> (side)];
            if (std::abs (caption.area.getCentreY() - button.getHeight() / 2) > 1) return false;
            if (! caption.detail.isEmpty()
                && (caption.detail.getY() < caption.area.getCentreY() + (row.nameFontHeight + 1) / 2
                    || caption.detail.getBottom() > button.getHeight() - 5)) return false;
        }
        return true;
    }
    static bool drawsSecondLine (const AppEntry& row) { return ! row.railText[1].detail.isEmpty(); }
    static bool verifyNameBoundary (AppEntry& row, const AppEntry::Snapshot& existing)
    {
        struct Name { const char* source; const char* line; };
        const std::array<Name, 4> names {{
            { "A long name for a test-only audio application\nPlayback", "A long name for a test-only audio application Playback" },
            { u8"音楽 🎧\nプレーヤー", u8"音楽 🎧 プレーヤー" },
            { u8"موسيقى\r\nKirin", u8"موسيقى Kirin" },
            { "Next app", "Next app" },
        }};
        auto fixture = existing;
        fixture.twoMix = true;
        for (auto name : names)
        {
            ++fixture.generation;
            juce::String::fromUTF8 (name.source).copyToUTF8 (fixture.selectedName.data(), fixture.selectedName.size());
            row.display (fixture);
            const auto wanted = displayableText (juce::String::fromUTF8 (name.line));
            const auto current = row.selectedAppName();
            if (current != wanted || row.railInput[1].name != wanted || row.app.getTitle() != i18n::tr ("APP: %1").replace ("%1", wanted)
                || row.app.getTooltip() != wanted || ! row.app.getDescription().contains (wanted))
                return false;
            auto menu = compareMenuItems (current, row.mayRematch(), true);
            juce::PopupMenu::MenuItemIterator first (menu);
            if (! first.next() || first.getItem().itemID != 3 || first.getItem().text != wanted
                || ! first.getItem().isTicked || first.getItem().isEnabled)
                return false;
        }
        return true;
    }

    static bool verifyIdleNextAction (const juce::Component& entry)
    {
        const auto* key = "Press APP to choose an app. Then follow the prompts. Audio is not saved.";
        const auto expected = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"APPでアプリを選択し、画面の案内どおりに進めます。音声は保存しません。") : juce::String (key);
        return entry.getTitle() == i18n::tr ("APP: %1").replace ("%1", expected) && entry.getDescription() == expected;
    }

    static bool verifyPriorWithMissingInput (AppEntry& row, const AppEntry::Snapshot& prior, int scale)
    {
        for (const auto& input : { std::pair {false, true}, std::pair {true, false},
                                   std::pair {false, false} })
        {
            auto missing = prior;
            missing.dawSignal = input.first; missing.appSignal = input.second;
            row.display (missing);
            const auto* key = missing.dawSignal ? "Last match: no APP input"
                : missing.appSignal ? "Last match: no DAW input" : "Last match: no inputs";
            const auto text = i18n::tr (key);
            text_style::ShownTextLog painted;
            const auto image = row.createComponentSnapshot (row.getLocalBounds(), true, float (scale));
            if (! image.isValid() || ! painted.texts().contains (text)
                || painted.hasOverwideLine (text) || ! row.app.getDescription().contains (text))
                return false;
        }
        return true;
    }

    static bool verify (AppEntry& row, const juce::String& stem, int scale)
    {
        const auto fail = [&] (const char* reason) {
            std::cerr << stem.toStdString() << ": " << reason << '\n';
            return false;
        };
        const auto min = app_rail::minimumForWidth (row.getWidth()), max = app_rail::maximumForWidth (row.getWidth());
        const auto px = row.railFontHeight;
        if (px < min || px > max || ! row.menuCaptionShown)
            return fail ("main rail labels must show together within the width-specific font limits");

        const auto& menu = row.railText[2];
        const auto caret = app_rail::caretCentre (row.more.getWidth());
        const auto margin = float (row.more.getWidth()) - app_rail::frameInset - caret - app_rail::caretHalfWidth;
        if (margin != app_rail::caretEdgeGap
            || caret - app_rail::caretHalfWidth - float (menu.area.getRight()) < 2.f)
            return fail ("menu caret must clear the label lane and have the same inset");

        const auto canFit = [&] (int sz) {
            for (int i : { 0, 1 })
            {
                const auto& c = row.railText[static_cast<std::size_t> (i)];
                if (! row.railLineFits (c.name, sz, c.area.getWidth(), c.area.getHeight())) return false;
            }
            return row.menuLineFits (menu, sz);
        };
        if (! canFit (px) || (px < max && canFit (px + 1)))
            return fail ("shared label height is not the largest that actually fits");
        for (int i : { 0, 1 })
        {
            const auto& c = row.railText[static_cast<std::size_t> (i)];
            if (row.nameFontHeight < px || row.nameFontHeight > app_rail::nameMaximum (row.getWidth(), row.daw.getHeight())
                || (! c.warning && ! row.railLineFits (c.name, row.nameFontHeight, c.area.getWidth(), c.area.getHeight())))
                return fail ("the two sound names are larger than their buttons allow");
        }

        const std::array<juce::Component*, 3> buttons { &row.daw, &row.app, &row.more };
        for (std::size_t i = 0; i < buttons.size(); ++i)
        {
            auto* button = buttons[i];
            const auto& caption = row.railText[i];
            text_style::ShownTextLog ink;
            // All rects below are from an individual button, never compared across coordinate spaces.
            (void) button->createComponentSnapshot (button->getLocalBounds(), true, float (scale));
            for (const auto& name : { caption.name, caption.second })
            {
                if (name.isEmpty()) continue;
                const int index = ink.texts().indexOf (name);
                if (index < 0 || ink.hasOverwideLine (name))
                    return fail ("visible caption is missing or would elide");
                const auto area = ink.areas()[static_cast<std::size_t> (index)];
                if (area.isEmpty() || ! button->getLocalBounds().toFloat().contains (area)
                    || (i == 2 && area.getRight() > caret - app_rail::caretHalfWidth - 2.f))
                    return fail ("actual painted label bounds overlap the caret lane or escape the button");
            }
        }
        return true;
    }
};
}

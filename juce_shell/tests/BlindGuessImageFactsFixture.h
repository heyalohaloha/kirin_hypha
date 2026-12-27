// Internal implementation fragment; included at its original scope.
            using ImageText = typography::BlindImageText;
            const auto expectedTitle = language == i18n::Language::japanese
                ? juce::String::fromUTF8 (u8"BLIND比較の結果") : juce::String ("BLIND RESULT");
            const auto titleIs = [&] (ImageText role, const juce::String& text) {
                return role == ImageText::title && text == expectedTitle;
            };
            require (! titleIs (ImageText::caption, expectedTitle)
                && ! titleIs (ImageText::title, expectedTitle + "?"), "non-title or altered wording is not exempt");
            int titleCount = 0;
            std::set<juce::String> allowed { "KIRIN HYPHA", "A/B BLIND", "PRE/POST BLIND", "SOURCE 1", "SOURCE 2",
                                             "SOURCE 1 / ", "SOURCE 2 / ", i18n::tr ("Selected"),
                                             i18n::tr ("SOURCE 1") + " / " + i18n::tr ("Selected"),
                                             i18n::tr ("SOURCE 2") + " / " + i18n::tr ("Selected"),
                                             blind_image::address, blind_image::closingText(facts),
                                             i18n::tr (juce::String::fromUTF8 (u8"— right")), i18n::tr (juce::String::fromUTF8 (u8"— not this time")),
                                             i18n::tr ("Which one is %1?").replace ("%1", facts.nameB) };
            juce::String prose;
            for (size_t i = 0; i < items.size(); ++i)
            {
                const auto& item = items[i];
                require (item.colour.isOpaque() && item.colour != COL_FLORA, "image text is opaque and not orange");
                require (canvas.contains (item.area) && item.font.getStringWidthFloat (item.text) <= item.area.getWidth() + 0.5f
                    && item.font.getHeight() * 2.0f >= 24.0f, "every line fits whole, at 12 px or more");
                for (size_t j = i + 1; j < items.size(); ++j)
                    require (! item.area.intersects (items[j].area), "image lines overlap: " + juce::String (variant) + " "
                        + item.text + " / " + items[j].text + " " + item.area.toString() + " / " + items[j].area.toString());
                const bool name = facts.nameA.contains (item.text) || facts.nameB.contains (item.text);
                if (titleIs (item.role, item.text)) ++titleCount;
                else if (! name && allowed.count (item.text) == 0) prose << item.text << " ";
                if (i + 2 < items.size()) require (item.area.getBottom() <= layout.rule, "everything else stands above the closing: "
                    + juce::String (language == i18n::Language::japanese ? "ja " : "en ") + juce::String (variant)
                    + " " + item.area.toString() + " above " + juce::String (layout.rule));
            }
            require (titleCount == 1, "one exactly localized BLIND title");
            const auto notes = (facts.loweredDb > 0.0 ? i18n::tr ("Lowered 2.0 dB to avoid clipping") : juce::String())
                + blind_image::detail::noteWithNames (facts);
            require (prose.removeCharacters (" ") == notes.removeCharacters (" "), "image facts " + juce::String (variant)
                + ": " + prose + " != " + notes);

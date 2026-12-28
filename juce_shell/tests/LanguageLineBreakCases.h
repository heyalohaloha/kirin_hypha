inline void verifyLineBreaking()
{
    const auto font = nativeTextFontLike (labelFont (presentation::forEditor (300, 200),
                                                     typography::TextRole::body));
    const auto sentence = utf8 (u8"DAW：取り込んだ範囲をもう一度再生できます。次の音源は自動で選択されます。");
    // Just too narrow for the closing 。: it must not stand alone at the start of a line, and
    // rather than leave "す。" behind, the paragraph breaks between its two sentences.
    const auto width = font.getStringWidthFloat (sentence.dropLastCharacters (1)) + 0.5f;
    const auto lines = text_style::japaneseLines (sentence, font, width);
    KIRIN_LANGUAGE_REQUIRE (lines.size() == 2
                            && lines[0] == utf8 (u8"DAW：取り込んだ範囲をもう一度再生できます。")
                            && lines[1] == utf8 (u8"次の音源は自動で選択されます。"));
    for (auto narrow = 60.0f; narrow < 400.0f; narrow += 5.0f)
        for (const auto& line : text_style::japaneseLines (sentence, font, narrow))
            KIRIN_LANGUAGE_REQUIRE (! line.startsWith (utf8 (u8"。")) && ! line.startsWith (utf8 (u8"、")));
    const auto brand = utf8 (u8"「Kirin OSについて」：製品、試用、購入の情報です。");
    for (auto narrow = 40.0f; narrow < 200.0f; narrow += 7.0f)
        for (const auto& line : text_style::japaneseLines (brand, font, narrow))
        {
            KIRIN_LANGUAGE_REQUIRE (! line.endsWith (utf8 (u8"「")));
            KIRIN_LANGUAGE_REQUIRE (! line.startsWith (utf8 (u8"」")) && ! line.startsWith (utf8 (u8"、")));
            KIRIN_LANGUAGE_REQUIRE (! line.endsWith ("Kiri") && ! line.startsWith ("rin"));
        }
    // At every width a line is a piece of the text as written: a break moved back to a clause keeps "dB 大きく" apart.
    const auto measured = utf8 (u8"周波数ごとの差は 1 kHz が一番大きく、B は A より 5.95 dB 大きくなりました。");
    for (const auto& text : { measured, brand, sentence })
        for (auto narrow = 120.0f; narrow < 620.0f; narrow += 1.0f)
            for (const auto& line : text_style::japaneseLines (text, font, narrow))
                KIRIN_LANGUAGE_REQUIRE (text.contains (line));
    // The height is those lines with a fifth of a line between them.
    for (const auto columns : { 1000, 160, 90 })
    {
        const auto count = static_cast<float> (
            text_style::japaneseLines (sentence, font, static_cast<float> (columns)).size());
        KIRIN_LANGUAGE_REQUIRE (std::abs (text_style::wrappedHeight (sentence, font, columns)
                                          - (count * font.getHeight() + (count - 1.0f) * 0.2f * font.getHeight()))
                                < 0.01f);
    }
}

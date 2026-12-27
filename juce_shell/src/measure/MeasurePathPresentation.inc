// DAW と PRE の今の状態の字。MeasureActions の class の中へ取り込む（500 行の分け。動きは変えない）。
    juce::String pathBlock, controlBlock;
    unsigned pathPresentation = 8u, pathPresentationLanguage = 0u;
    void setMeasurePath (bool live, bool playing, bool paired)
    {
        // This memo is only the visible DAW/PRE text, not a measurement or start check.
        const auto presentation = (live ? 1u : 0u) | (playing ? 2u : 0u) | (paired ? 4u : 0u);
        const auto language = i18n::revision();
        if (presentation == pathPresentation && language == pathPresentationLanguage) return;
        pathPresentation = presentation;
        pathPresentationLanguage = language;
        pathBlock = ! paired ? "BLOCKED PAIR" : ! live ? "BLOCKED CLOCK"
                  : playing ? "BLOCKED PLAYING" : "BLOCKED ADMISSION";
        const auto state = i18n::tr (! live ? "DAW timing unverified" : playing ? "DAW: PLAYING" : "DAW: STOPPED")
                          + "    " + i18n::tr (paired ? "PRE: PAIRED" : "PRE not connected");
        if (state == measurement.pathState) return;
        measurement.pathState = state;
        repaint (bodyArea);
    }
    void describeAutoReturn()
    {
        const auto back = i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"AUTOの結果一覧に戻る") : juce::String ("Return to AUTO results");
        measureAuto.setDescription (back);
        measureAuto.setTooltip (back);
    }

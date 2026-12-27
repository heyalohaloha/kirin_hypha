// Included in View; this is a notice, not an admission condition.
private:
    double genericPreparationSince {};
    bool genericPreparationNotified {};
    void noticeLongPreparation (bool ready, const juce::String& blocker)
    {
        const auto generic = ! ready && measurePanelVisible() && ! measureDisclosureBlocked
            && displayedMeasureMode != 1u && blocker == "BLOCKED ADMISSION";
        if (! generic) { genericPreparationSince = 0; genericPreparationNotified = false; return; }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (! genericPreparationSince || now < genericPreparationSince)
        { genericPreparationSince = now; genericPreparationNotified = false; }
        const auto key = signal_product::longPreparationFeedback (generic, now - genericPreparationSince,
            { pathBlock.toRawUTF8(), pathBlock.getNumBytesAsUTF8() });
        if (key.empty() || genericPreparationNotified || ! onActionNotice) return;
        genericPreparationNotified = true;
        onActionNotice (i18n::tr (measure_face::MeasureLayout::blockText (juce::String::fromUTF8 (key.data(), static_cast<int> (key.size())))));
    }

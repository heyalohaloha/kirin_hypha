// Included inside observatory::View. Only a supplied ordinary POST sideband
// may populate this callback; no command or completed result read occurs here.
    std::function<std::optional<measure_face::current_item::ViewPoll> (std::uint64_t)> readCurrentAutoItem;
    std::function<bool()> screenReaderActive; // supplied by the editor; without it nothing is spoken
    measure_face::current_item::AnnouncementClock currentItemSpeech;
    void clearCurrentAutoItem()
    {
        currentItemSpeech.hidden();
        if (measurement.currentAutoItem.clear()) { resultSurface.updateKeyboardSurface(); repaint (bodyArea); }
    }
    void syncCurrentAutoItem()
    {
        using Stage = measure_face::SessionStage;
        const auto& current = measurement.automatic;
        if (autoPresented() && (current.stage == Stage::stopped || current.stage == Stage::complete
            || current.stage == Stage::failed))
        {
            currentItemSpeech.hidden();
            if (measurement.currentAutoItem.retireCurrent (current.run)) { resultSurface.updateKeyboardSurface(); repaint (bodyArea); }
            return;
        }
        const bool visible = autoPresented() && ! measurement.autoBodyIncomplete
            && measurement.nextStartReason.isEmpty() && ! current.status.startsWith ("BLOCKED ")
            && (current.stage == Stage::measuring || current.stage == Stage::history
                || current.stage == Stage::refining);
        if (! visible || ! readCurrentAutoItem) { clearCurrentAutoItem(); return; }
        const auto generation = measureFileModeGeneration();
        const auto update = readCurrentAutoItem (generation);
        auto& shown = measurement.currentAutoItem;
        const auto previousPoll = shown.lastAcceptedPoll();
        if (shown.replace (visible, current.run, generation, update)) { resultSurface.updateKeyboardSurface(); repaint (bodyArea); }
        if (! update || ! update->item || ! shown.visibleFor (current.run)
            || update->serial <= previousPoll || update->serial != shown.lastAcceptedPoll()) return;
        const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        if (! isShowing() || ! messages || ! messages->isThisTheMessageThread()) return;
        using namespace measure_face::current_item;
        const auto& item = *update->item;
        const auto& expected = update->expected;
        const auto clock = juce::Time::getMillisecondCounterHiRes();
        if (! std::isfinite (clock) || clock < 0.0 || clock >= 0x1p64) return;
        const auto now = static_cast<std::uint64_t> (clock);
        const auto spoken = currentItemSpeech.select ({ item.item, item.list, item.native.take, item.ordinal },
            expected.phase, expected.list, expected.native.take, expected.ordinal, now,
            screenReaderActive && screenReaderActive(), i18n::current() == i18n::Language::japanese);
        if (spoken)
            juce::AccessibilityHandler::postAnnouncement (
                juce::String::fromUTF8 (spoken->label.data(), static_cast<int> (spoken->label.size())),
                juce::AccessibilityHandler::AnnouncementPriority::low);
    }

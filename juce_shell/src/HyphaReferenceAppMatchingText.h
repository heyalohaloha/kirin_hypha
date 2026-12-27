// Included inside AppEntry. Transport comes from the existing editor view.
private:
    app_compare::AppMatchStatusCopy matchCopy;
    app_compare::DawPlaybackView dawPlayback = app_compare::DawPlaybackView::unknown;

    // The matching title's own question, for the parts outside the title.
    app_compare::MatchAsk matchAsk() const noexcept
    {
        return app_compare::matchAsk (state, dawPlayback);
    }
    bool asksApp() const noexcept { return app_compare::asksApp (matchAsk()); }

    bool showFirstMatchLabel() const noexcept
    {
        return displayLanguage == i18n::Language::japanese && state.twoMix && state.phase == Phase::ready
            && ! returningToDaw() && ! mayRematch();
    }
    bool matching() const noexcept
    {
        return state.phase == Phase::matching && ! state.matchPaused && state.matchPercent < 100;
    }
    bool advancing() const noexcept { return app_compare::matchAdvancing (state, dawPlayback); }
    // APP の釦の説明。一時停止と収集中は、題・行・メニューと同じ判定から言う。
    juce::String pausedDetail (const juce::String& app) const
    {
        return i18n::tr (app_compare::pausedLineKey (matchAsk(), dawPlayback, state.dawTicks))
            .replace ("%1", app.isNotEmpty() ? app : "APP");
    }
    juce::String advancingDetail (const juce::String& app) const
    {
        const bool appLeft = state.appTicks < app_compare::matchWindowTicks, dawLeft = state.dawTicks < app_compare::matchWindowTicks;
        if (appLeft && dawLeft) return i18n::tr ("Both sources detected. Output stays on DAW while matching.");
        if (appLeft || dawLeft) return i18n::tr (app_compare::matchRunningKey (state));
        return i18n::tr ("Checking %1 and DAW").replace ("%1", app.isNotEmpty() ? app : "APP");
    }

    const char* dawMatchGuidanceKey() const noexcept
    {
        if (state.rematchWaitsForDaw) // 再 MATCH の待ちは、次の一手を 1 つだけ言う（rematchWaitKey と同じ分け方）。
            return dawPlayback == app_compare::DawPlaybackView::playing ? "Try a clearer DAW passage" : "Play the DAW";
        // 合わせ終わった後は「合わせるための音」の話ではない。アプリも無音かで言い方を替えない。
        if (state.matchPercent >= 100 && ! state.dawSignal && dawPlayback == app_compare::DawPlaybackView::playing)
            return "No DAW audio. Check input";
        if (const auto* hint = app_compare::dawMatchInputKey (dawPlayback, state.dawSignal && ! state.dawRejected,
                state.dawTicks >= app_compare::matchWindowTicks && app_compare::asksDaw (matchAsk()) ? 0 : state.dawTicks))
            return hint;
        return "Check DAW playback and input";
    }

    // Playback, audio acquisition and command state are not changed by this shared UX copy.
    const char* ordinaryReturnCopy() const noexcept
    {
        const bool plainReason = state.reason == Reason::none || state.reason == Reason::returned
            || state.reason == Reason::stopped;
        if (!state.twoMix || !plainReason) return nullptr;
        if (const auto* pending = app_compare::activeReturnDisplayKey (state, dawPlayback)) return pending;
        return state.replacementFailure == Reason::none ? app_compare::returnPhaseDisplayKey (state) : nullptr;
    }

public:
    void setDawPlaybackView (app_compare::DawPlaybackView view) noexcept { dawPlayback = view; }
    void noteAcceptedRematchForDisplay (std::uint64_t generation, std::int64_t pid) noexcept
    {
        matchCopy.rematchRequested (state, generation, pid);
    }

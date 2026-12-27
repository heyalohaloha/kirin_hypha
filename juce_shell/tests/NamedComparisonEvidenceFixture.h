// Included in the existing native footer contract's anonymous namespace.
void verifyNamedComparisonEvidence (observatory::View& post)
{
    using hypha::live_compare_ui::DisplayTransport;
    using hypha::live_compare_ui::NamedMatchToastScope;
    using hypha::live_compare_ui::NamedMatchToastView;
    using hypha::live_compare_ui::namedMatchToastView;
    const NamedMatchToastScope hint {22, 8, hypha::live_compare::SignalHint::postSilent};
    require (namedMatchToastView (hint, true, 22, 8, 8, DisplayTransport::playing) == NamedMatchToastView::detailed,
             "valid same-window MATCH detail remains distinct from the current transport advice");
    require (namedMatchToastView (hint, true, 22, 8, 8, DisplayTransport::unknown) == NamedMatchToastView::generic
        && namedMatchToastView (hint, true, 22, 8, 8, DisplayTransport::stopped) == NamedMatchToastView::generic,
        "a previously proven side-specific detail downgrades to a previous-action summary");
    auto downgraded = hint;
    downgraded.detailStillCurrent = false;
    require (namedMatchToastView (downgraded, true, 22, 8, 8, DisplayTransport::playing) == NamedMatchToastView::generic
        && namedMatchToastView (downgraded, true, 22, 9, 9, DisplayTransport::playing) == NamedMatchToastView::retire,
        "recovered reports cannot reassert old detail, and a new run still drops the old summary");
    require (namedMatchToastView (hint, true, 23, 8, 8, DisplayTransport::playing) == NamedMatchToastView::retire
        && namedMatchToastView (hint, true, 22, 8, 9, DisplayTransport::playing) == NamedMatchToastView::retire
        && namedMatchToastView (hint, true, 22, 9, 9, DisplayTransport::playing) == NamedMatchToastView::retire,
        "new generation, in-read transition or reused generation in a new run retires only the scoped copy");
    require (namedMatchToastView (hint, false, 22, 8, 8, DisplayTransport::playing) == NamedMatchToastView::retire
        && namedMatchToastView (hint, true, 22, 8, 8, DisplayTransport::offline) == NamedMatchToastView::retire,
        "dedicated ending, offline and anonymous displays take precedence");
    require (namedMatchToastView ({}, true, 22, 8, 8, DisplayTransport::playing) == NamedMatchToastView::generic,
             "ordinary unscoped feedback does not acquire a specific detail");
    using Evidence = hypha::live_compare_ui::NamedComparisonEvidence;
    using hypha::live_compare_ui::hasMeasuredMatchDetail;
    using hypha::live_compare_ui::namedComparisonEvidence;
    using hypha::live_compare_ui::namedComparisonEvidenceNotice;
    const auto state = [] (DisplayTransport transport, bool sameRun = true, bool timing = true,
                            bool preparing = false, bool held = false, bool pending = false)
    {
        return namedComparisonEvidence (true, transport, sameRun, timing, preparing, held, pending);
    };
    require (state (DisplayTransport::stopped) == Evidence::stopped, "fresh host stop, not missing input");
    require (state (DisplayTransport::unknown) == Evidence::transportUnknown, "missing transport is not stop");
    require (state (DisplayTransport::playing, false) == Evidence::transportUnknown, "new run across the view read is unknown");
    require (state (DisplayTransport::playing, true, false) == Evidence::awaitingPassage, "play report is not timing evidence");
    require (state (DisplayTransport::playing, true, true, true) == Evidence::awaitingPassage, "resume preparation has no current comparison");
    require (state (DisplayTransport::playing, true, true, false, true) == Evidence::awaitingPassage,
             "retaining an old MATCH does not confirm the current passage");
    require (state (DisplayTransport::playing, true, true, false, false, true) == Evidence::awaitingPassage,
             "staged gain does not supply an applied receipt");
    require (state (DisplayTransport::playing) == Evidence::none, "settled timing restores ordinary help, not a new measurement claim");
    require (state (DisplayTransport::offline) == Evidence::none, "offline uses the existing dedicated help");
    require (namedComparisonEvidence (false, DisplayTransport::unknown, false, false, true, true, true) == Evidence::none,
             "this does not show past the named session");
    require (hasMeasuredMatchDetail (true, true, true, 4.0), "finite, bound PCM duration supplies MATCH detail");
    require (! hasMeasuredMatchDetail (true, true, true, 0.0), "no PCM duration is not an observed zero result");
    require (! hasMeasuredMatchDetail (true, false, true, 4.0), "untagged duration is not this comparison");
    require (! hasMeasuredMatchDetail (true, true, false, 4.0), "unproved PCM is not a comparison");
    require (! hasMeasuredMatchDetail (false, true, true, 4.0), "failed plan does not supply measured detail");
    require (! hasMeasuredMatchDetail (true, true, true, HUGE_VAL),
             "nonfinite duration does not supply measured detail");
    post.setSize (900, 600);
    auto* match = control (post, "observatory-live-match");
    auto* end = control (post, "observatory-live-end");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const bool ab : { false, true })
        {
            observatory::LiveCompareFooter footer;
            footer.active = footer.matched = footer.following = true;
            footer.candidate = ab;
            footer.preGainTenthsDb = 17;
            post.setLiveCompareFooter (footer);
            const auto normalLabel = match->getButtonText();
            const auto normalHelp = match->getDescription();
            for (const auto phase : { Evidence::transportUnknown, Evidence::stopped, Evidence::awaitingPassage })
            {
                footer.matchEvidence = phase; // changing only the proof changes AX and tooltip, not the action
                post.setLiveCompareFooter (footer);
                const juce::String key (namedComparisonEvidenceNotice (phase));
                const auto expected = i18n::tr (key);
                require ((expected != key) == (language == i18n::Language::japanese)
                         && match->getDescription().startsWith (expected)
                         && match->getTooltip() == match->getDescription()
                         && match->getDescription() != normalHelp,
                         "fresh localized evidence replaces the active-following claim in ordinary help");
                require (match->getButtonText() == normalLabel && match->isEnabled() && end->isEnabled()
                            && end->isVisible() && post.operationsMenuAnchor().isVisible(),
                         "ordinary MATCH and END controls and MENU stay available");
            }
            footer.matchEvidence = Evidence::none;
            post.setLiveCompareFooter (footer);
            require (match->getDescription() == normalHelp, "same run with settled timing restores existing instructions");
        }
    }
    post.setLiveCompareFooter ({});
}

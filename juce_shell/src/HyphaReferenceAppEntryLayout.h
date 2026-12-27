// Included inside AppEntry: where the entry and its three controls sit.
    // A single geometry boundary for the editor and offscreen renderer. An active
    // Reference return control must not be covered, even by an APP explanation.
    juce::Rectangle<int> layoutIn (juce::Rectangle<int> body, const Snapshot& snapshot,
                                  bool keepReference, bool access, bool returnControl, int footerTop = -1,
                                  app_compare::AppProtectionFacts protectionFacts = {})
    {
        const auto original = body;
        if (footerTop >= 0) body.setBottom (juce::jlimit (body.getY(), body.getBottom(), footerTop - 4));
        const bool shown = snapshot.phase != Phase::hidden && body.getWidth() >= 248 && body.getHeight() >= 28;
        setVisible (shown);
        if (! shown)
        {
            retireWaitPresentation();
            return original;
        }
        const auto height = controls (body.getWidth()).height;
        // An outdated helper only says so: it never takes the place of a Reference in use.
        const bool idle = snapshot.phase == Phase::idle || snapshot.reason == Reason::helperOutdated;
        const bool takeBody = snapshot.twoMix && ! returnControl && (! idle || (! keepReference && ! access));
        const int message = idle && access && snapshot.twoMix && ! keepReference ? (body.getWidth() > 500 ? 42 : 22) : 0;
        const int rail = juce::jmin (body.getHeight(), height + juce::jmax (bottomGap, controls (body.getWidth()).pad) + message); // resized と同じ下の余白
        setBounds (takeBody ? body : body.removeFromBottom (rail));
        display (snapshot, protectionFacts);
        return takeBody ? juce::Rectangle<int>{} : body;
    }
    // 閉じた知らせは、始める前の面として並べる（editor が毎回の並べ直しの前に通す）。
    Snapshot presented (const Snapshot& snapshot) noexcept { return endedNotice.presented (snapshot); }
    void resized() override
    {
        const auto d = controls (getWidth());
        const auto h = juce::jmin (d.height, juce::jmax (0, getHeight() - bottomGap));
        const int pad = juce::jmin (juce::jmax (bottomGap, d.pad), juce::jmax (0, getHeight() - h));
        const bool ja = displayLanguage == i18n::Language::japanese;
        const int optionsWidth = juce::jmax (d.more, getWidth() >= 500 ? (ja ? 128 : 108) : (ja ? 96 : 52));
        const int w = juce::jlimit (0, d.width, (getWidth() - optionsWidth - 2 * d.gap) / 2);
        const int shift = ja ? juce::jlimit (0, 16, 90 - w) : 0;
        const int x = (getWidth() - 2 * (w + d.gap) - optionsWidth) / 2, y = getHeight() - h - pad;
        daw.setBounds (x, y, juce::jmax (0, w - shift), h);
        app.setBounds (x + w - shift + d.gap, y, w + shift, h);
        more.setBounds (x + 2 * (w + d.gap), y, optionsWidth, h);
        refreshRailTypography();
        placeChooseApp();
    }

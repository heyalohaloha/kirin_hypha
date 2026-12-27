    void paint (juce::Graphics& g) override
    {
        g.fillAll (BG);
        auto area = getLocalBounds().withBottom (daw.getY()).reduced (3, 1);
        if (! state.twoMix || area.getHeight() < 16) return;
        auto name = selectedAppName();
        if (name.isEmpty()) name = "APP";
        const bool wide = getWidth() >= 520;
        const bool large = getWidth() >= 720;
        const auto heading = large ? 32.f : wide ? 23.f : getWidth() >= 360 ? 17.f : 15.f;
        const auto label = large ? 19.f : wide ? 16.f : 15.f;
        const auto grey = COL_MUTED.interpolatedWith (COL_NORMAL, .86f);
        const auto ice = COL_SPECTRUM_DELTA_BR;
        const auto tr = [] (const char* key) { return hypha::i18n::tr (key); };
        // Keep the action visible even if the source name is unusually long.
        // The first row and the menu retain the original display label.
        const auto named = [&] (const char* key, bool headline = false) {
            const auto pattern = tr (key);
            auto text = pattern.replace ("%1", name);
            if (! headline) return text;
            const auto font = labelFont (displayTextFont (text, presentationContext, typography::TextRole::body,
                                               typography::Composition::information, area.toFloat()), heading);
            const auto usable = juce::jmin (area.getWidth(), more.getRight() - daw.getX());
            if (font.getStringWidth (text) <= usable) return text;
            text = pattern.replace ("%1", name.substring(0,1) + juce::String::fromUTF8("…"));
            int first = 1, last = name.length() - 1;
            while (first <= last)
            {
                const auto n = first + (last - first) / 2;
                const auto shortName = name.substring (0, n).trimEnd() + juce::String::fromUTF8 ("…");
                const auto candidate = pattern.replace ("%1", shortName);
                if (font.getStringWidth (candidate) <= usable) { text = candidate; first = n + 1; }
                else last = n - 1;
            }
            return text;
        };
        const auto centre = juce::Justification::centred;
        const auto message = [&] (const juce::String& joined) {
            const auto text = joined.replace (juce::String::fromUTF8 (u8"。 "), juce::String::fromUTF8 (u8"。"));
            // Critical status must remain readable in narrow views; anonymous app
            // names still have their own independent optional ellipsis.
            const auto drawSize = juce::jmin (heading, float (area.getHeight()) - 2.f);
            auto bottom = g.getCurrentFont();
            const auto tryMessage = [&] (float size) {
                const auto fitted = labelFont (displayTextFont (text, presentationContext,
                    typography::TextRole::body, typography::Composition::information, area.toFloat()), size);
                bottom = fitted;
                if (text_style::shownWrappedHeight (text, fitted, area.getWidth(), text_style::LabelPolicy::fixed)
                    > float (area.getHeight())) return false;
                g.setFont (labelFont (fitted, size)); g.setColour (COL_NORMAL);
                text_style::drawLines (g, text, area, centre, 2, text_style::LabelPolicy::fixed);
                return true;
            };
            if (tryMessage (drawSize)) return;
            const auto floor = juce::jmin (12.f, drawSize);
            // A narrow pane can fit the complete reason at an intermediate legal size.
            // Never reduce below the ordinary 12 px floor, or increase a very short pane's size.
            for (auto size = juce::jmin (drawSize, label); ; size = juce::jmax (floor, size - .5f))
            {
                if (tryMessage (size)) return;
                if (size <= floor) break;
            }
            // A constrained rail still exposes the full accessible text in the APP tooltip.
            line (g, text, area, bottom.getHeight(), COL_NORMAL, centre);
        };
        // A locally requested DAW return can still be waiting even when the
        // authenticated helper replied Busy and did not advance its phase.
        if (const auto* key = app_compare::activeReturnDisplayKey (state, dawPlayback))
            return message (tr (key));
        // 選んでいる物を保ったまま一覧が読めなかった時は、理由の下に次の 1 手を分けて出す。
        if (state.replacementFailure == Reason::appListFailed && state.selectedPid > 1
            && area.getHeight() >= int (2.f * heading + 2.f * label + 12.f))
        {
            const auto why = tr ("App list could not load") + " / " + tr ("Current app selection kept.");
            auto block = appStatusBlock (area, heading * 2.f + 2.f, label, wide);
            line (g, why, block.removeFromTop (int (heading * 2.f + 4.f)), heading, COL_NORMAL, centre);
            line (g, tr ("To read the list again, open the compare menu."), block, label, COL_FLORA_BR, centre);
            return;
        }
        if (const auto* failure = app_compare::replacementFailureKey (state.replacementFailure))
            return message (tr (failure)
                + (state.replacementFailure == Reason::appListFailed && state.selectedPid>1
                    ? " / "+tr("Current app selection kept.") : juce::String{}));
        if (state.phase == Phase::idle)
        {
            if (chooseApp.isVisible()) // the words stay above the button
                area = area.withHeight (app_rail::pickerPromptHeight (area.getHeight(), int (heading)));
            if (state.volumeNeedsHand) return message (tr ("Restore that app's volume in Windows Volume Mixer."));
            return message (tr (returningToDaw() ? "Wait for normal DAW output before comparing again."
                : chooseApp.isVisible() ? "Choose an app to compare" : "Press APP to choose an app."));
        }
        if (state.phase == Phase::unavailable)
        {
            // Retiring a route clears its choice. Never suggest that a previous
            // name, playback position or level can be used to resume it.
            const auto why = state.reason;
            const auto compactReason = [] (Reason cause) -> const char* {
                switch (cause) {
                case Reason::permission: return "Capture permission denied";
                case Reason::closed: return "Selected app closed";
                case Reason::outputDeviceChanged: return "Mac output device changed";
                case Reason::helperExited: return "Audio helper exited";
                case Reason::deadline: return "Comparison timed out";
                case Reason::protectedAudio: return "Protected audio";
                case Reason::captureUnavailable: return "App audio unavailable";
                case Reason::windowsOutputInvalidated: return "Windows audio route changed";
                case Reason::volumeRecordsFull: return "App volumes not restored";
                case Reason::volumeLevelsDiffer: return "App volumes differ";
                case Reason::owner: return "Comparison interrupted";
                case Reason::startFailure: return "Comparison did not start";
                case Reason::level: return "Levels not matched";
                case Reason::noSignal: return "No source signal";
                case Reason::appListFailed: return "App list could not load";
                case Reason::noEligibleAppListed: return "No app listed";
                    default: return nullptr;
                }
            };
            // These tooltips already include the next step. Wrap them together
            // so neither the reason nor the wait for normal output is clipped.
            if (why == Reason::hostRateChanged || why == Reason::deadline || why == Reason::helperOutdated)
                return message (app.getTooltip());
            const auto* compactKey = compactReason (why);
            const auto reasonHeading = compactKey ? tr (compactKey) : app.getTooltip();
            if (returningToDaw())
            {
                const auto step = tr ("Wait for normal DAW output before comparing again.");
                if (area.getHeight() < int (heading + label + 4.f)) return message (step);
                auto block = appStatusBlock (area, heading, label, wide);
                line (g, reasonHeading, block.removeFromTop (int (heading + 2.f)), heading, COL_NORMAL, centre);
                line (g, step, block, label, COL_FLORA_BR, centre);
                return;
            }
            if (! app_compare::appCaptureOsSupported()) return message (app.getTooltip());
            if (why == Reason::captureUnavailable) return message (app.getTooltip());
            if (why != Reason::closed && why != Reason::captureUnavailable && why != Reason::windowsOutputInvalidated
                && why != Reason::outputDeviceChanged
                && why != Reason::helperExited && why != Reason::startFailure && why != Reason::owner
                && why != Reason::appListFailed && why != Reason::noEligibleAppListed)
            {
                if (compactKey && area.getHeight() >= int (heading + label + 4.f))
                {
                    // The next step keeps a second row rather than ending in "…".
                    const auto rows = rowsFor (app.getTooltip(), area.getWidth(), label);
                    if (rows > 1 && area.getHeight() < int (heading + 2.f * label + 8.f)) return message (app.getTooltip());
                    auto block = appStatusBlock (area, heading + float (rows - 1) * label, label, wide);
                    line (g, reasonHeading, block.removeFromTop (int (heading + 2.f)), heading, COL_NORMAL, centre);
                    line (g, app.getTooltip(), block, label, COL_FLORA_BR, centre);
                    return;
                }
                return message (app.getTooltip());
            }
            const auto* recovery = app_compare::routeRecoveryMatchKey (why, returningToDaw());
            const auto step = tr (why == Reason::closed ? "Reopen the app, then choose again and match levels."
                : recovery != nullptr ? recovery
                : why == Reason::windowsOutputInvalidated ? "Check app output, then press APP."
                : why == Reason::noEligibleAppListed ? "Open an app here, then press APP."
                : "Press APP to choose again.");
            if (area.getHeight() < int (heading + label + 4.f)) return message (step);
            auto block = appStatusBlock (area, heading, label, wide);
            line (g, reasonHeading, block.removeFromTop (int (heading + 2.f)), heading, COL_NORMAL, centre);
            line (g, step, block, label, COL_FLORA_BR, centre);
            return;
        }
        if (const auto* key = app_compare::returnPhaseDisplayKey (state))
            return message (tr (key));
        if (state.phase == Phase::ready)
            return message (tr ("App selected. Press the app button to start comparing."));
        if (! active() || state.phase == Phase::opening || state.phase == Phase::choosing || state.selectedPid <= 1)
        {
            area = area.withHeight (app_rail::pickerPromptHeight (area.getHeight(), int (heading)));
            return message (tr (chooseApp.isVisible() ? "Choose an app to compare" : "Choose an app to start"));
        }
        const bool live = state.hostLive && ! state.awaitingAOutput;
        const bool signal = live && state.appSignal, dawInput = live && state.dawSignal;
        const bool ready = state.matchPercent == 100;
        const auto matchStatus = app_compare::matchDisplay (state);
        const bool currentMatch = dawPlayback != app_compare::DawPlaybackView::stopped
            && matchStatus == app_compare::MatchDisplay::current;
        const bool heard = listening();
        const bool dawSide = live && state.phase == Phase::listening && ready && ! state.hearingApp
            && ! state.appOutputUnconfirmed && ! state.outputSilent;
        const bool limited = protection.emphasize;
        const bool advancing = this->advancing();
        const auto rows = app_compare::matchRows (state, dawPlayback);
        const bool appDone = rows.appDone, dawDone = rows.dawDone;
        const auto playApp = named ("Play in %1", true), playDaw = tr (dawMatchGuidanceKey());
        juce::String title, detail, level;
        if (state.awaitingAOutput || state.localDawOutputPending)
            title = level = tr (app_compare::waitingForDawOutputKey (dawPlayback));
        else if (! live)
        {
            const auto* wait = matching() ? app_compare::matchingWaitKey (matchAsk(), dawMatchGuidanceKey()) : nullptr;
            title = wait != nullptr ? named (wait, true) : playDaw;
            if (matching()) detail = tr (matchAsk() == app_compare::MatchAsk::both ? "Play both. You hear the DAW until matching finishes." : "Output while matching: DAW");
            if (state.phase == Phase::matching && state.matchPaused)
                detail = named (app_compare::pausedLineKey (matchAsk(), dawPlayback, state.dawTicks));
            level = tr ("Waiting for input");
        }
        else if (state.matchPaused)
        {
            title = tr ("DAW selected");
            detail = named (app_compare::pausedLineKey (matchAsk(), dawPlayback, state.dawTicks));
            level = tr ("Match paused");
        }
        else if (heard)
        {
            title = named ("Listening to %1", true);
            detail = protection.levelKey ? juce::String {} : tr ("Switch to the DAW with the DAW button.");
            level = protection.levelKey ? app_levels::protectionLevelText (protection) : tr (app_compare::appMatchCompletionKey (state, dawPlayback, matchCopy.completedKey()));
        }
        else if (state.rematchWaitsForDaw && ! state.outputSilent)
        {
            title = playDaw;
            detail = tr ("Your last level match is kept.");
            level = tr (app_compare::appMatchCompletionKey (state, dawPlayback, matchCopy.completedKey()));
        }
        else if (dawSide)
        {
            title = dawInput ? tr ("DAW selected") : playDaw;
            detail = signal ? tr ("Press the app's name to hear it.") : playApp;
            level = tr (app_compare::appMatchCompletionKey (state, dawPlayback, matchCopy.completedKey()));
        }
        else if (ready)
        {
            title = rows.dawNext ? (rows.appNext ? named ("Play the DAW and %1", true) : playDaw)
                                 : signal ? named ("Checking %1 output", true) : playApp;
            if (state.outputSilent || ! signal) detail = tr (state.outputSilent ? "No app audio, so the output is silent. Press DAW to hear the DAW."
                                                          : "No app audio now. Your last level match is kept.");
            level = tr (app_compare::appMatchCompletionKey (state, dawPlayback, matchCopy.completedKey()));
        }
        else if (matching())
        {
            const auto ask = matchAsk();
            if (const auto* wait = app_compare::matchingWaitKey (ask, dawMatchGuidanceKey()))
                title = named (wait, true);
            else if (appDone && dawDone) title = named ("Checking %1 and DAW", true);
            else title = named (state.matchPercent ? (wide ? "Matching %1 and DAW" : "%1 and DAW: matching")
                                                    : (wide ? "Receiving %1 and DAW" : "%1 and DAW: received"), true);
            detail = tr (ask == app_compare::MatchAsk::both ? "Play both. You hear the DAW until matching finishes."
                                             : "Output while matching: DAW");
            if (const auto* waiting = app_compare::firstPairWaitingDisplayKey (state)) level = tr (waiting);
            else level = advancing ? tr ("Matching %1%").replace ("%1", juce::String (int (state.matchPercent)))
                                   : tr (ask != app_compare::MatchAsk::none ? "Waiting for input" : "Matching");
        }
        else title = level = tr ("Preparing comparison.");
        // A press measures beside what is heard: only its own row and the line under the title speak of it.
        const bool rematching = app_compare::showingRematch (state);
        if (live && rematching)
        {
            if (! state.outputSilent)
                if (const auto* step = app_compare::rematchStepKey (state, dawPlayback)) detail = tr (step);
            level = state.rematchMeasuring ? tr ("Matching %1%").replace ("%1", juce::String (int (state.rematchPercent)))
                                           : tr ("Waiting for measurement");
        }
        if (appWaitingLong && ! state.matchPaused) // a paused match keeps its next press on the page
            detail = tr (large && app_compare::appSilentAsioKey (true) != nullptr ? app_compare::appSilentAsioKey (true)
                : "Check app playback, volume and audio permission. Compare menu: Choose another app.");
        else if (audioSharingHint)
            detail = tr (wide ? "If ASIO is using the same device, try Windows Audio or another output."
                              : "If ASIO: try Windows Audio.");
        const auto [handedOff, deficit, peak] = app_levels::present (state, protection, live, heard, title, detail, level);
        const auto amountText = app_levels::currentAmountText (state, matchCopy, false, protection);
        const bool showsAmount = ! rematching && dawPlayback != app_compare::DawPlaybackView::stopped
            && amountText.isNotEmpty() && ! handedOff && ! deficit && ! peak && ! limited;
        if (showsAmount)
        {
            const int rowWidth = juce::jmin (area.getWidth(), more.getRight() - daw.getX()) - (wide ? 20 : 4);
            const int textBudget = rowWidth - (large ? 40 : wide ? 32 : 20) - 12;
            const auto fitsAmount = [&] (const juce::String& text) {
                const auto font = labelFont (displayTextFont (text, presentationContext, typography::TextRole::body,
                    typography::Composition::information, area.toFloat()), wide ? label : 14.f);
                return text_style::shownWidth (font, text) + 4 <= float (textBudget);
            };
            if (fitsAmount (amountText)) level = amountText;
            else if (const auto compact = app_levels::currentAmountText (state, matchCopy, true, protection); fitsAmount (compact))
                level = compact;
            // Otherwise keep the established completion caption.
        }
        // 「完了」だけで量が出ない時（この画面で合わせる所を見ていない時）は、量の出し方を 1 行で言う。
        if (heard && ! rematching && ! showsAmount && amountText.isEmpty() && ! handedOff && ! deficit && ! peak && ! limited
            && matchStatus == app_compare::MatchDisplay::current && detail.isNotEmpty())
            detail += " " + tr ("To see the matched amount, match again from the compare menu.");
        const auto* previousMatchHint = live && ! handedOff && ! rematching ? app_compare::matchDisplayHint (matchStatus) : nullptr;
        if (previousMatchHint != nullptr)
        {
            if (peak) detail = level; // keep the live output warning separate from the previous match
            if (!deficit) level = tr (previousMatchHint);
        }
        const int headRoom = detail.isNotEmpty() && matching() ? 30 : 24;
        const auto rowH = juce::jlimit (18, large ? 50 : wide ? 34 : 24, (area.getHeight() - headRoom) / 4);
        if (area.getHeight() < 4 * rowH + 16)
            return message (protection.nextKey ? tr (protection.nextKey)
                : deficit || peak || handedOff || showsAmount || previousMatchHint != nullptr ? level
                : audioSharingHint ? tr ("Check audio device sharing") : title);
        const auto width = juce::jmin (area.getWidth(), more.getRight() - daw.getX());
        area = area.withSizeKeepingCentre (width, area.getHeight());
        area.removeFromBottom (juce::jlimit (0, large ? 19 : wide ? 11 : 3, area.getHeight() - 4 * rowH - headRoom));
        const auto wholeStatusArea = area;
        auto steps = area.removeFromBottom (4 * rowH);
        if (protection.nextKey)
        {
            const auto required = int (heading + 2.f + label * rowsFor (detail, width, label) + (wide ? 12 : 0) + 6.f);
            if (app_compare::appProtectionActionNeedsOwnLine (protection, area.getHeight(), required))
            {
                area = wholeStatusArea;
                return message (tr (protection.nextKey));
            }
        }
        const auto tint = heard ? ice : dawSide || state.matchPaused ? COL_FLORA_BR : COL_NORMAL;
        if (detail.isNotEmpty() && area.getHeight() >= int (heading + label + 2.f))
        {
            const int gap = wide ? 12 : 0;
            const int extra = (rowsFor (detail, width, label) - 1) * int (label + 2.f);
            auto lines = area.withSizeKeepingCentre (width, juce::jmin (area.getHeight(), int (heading + label) + gap + 6 + extra));
            line (g, title, lines.removeFromTop (int (heading + 2.f)), heading, tint, centre);
            lines.removeFromTop (gap);
            line (g, detail, lines, label, matching() ? COL_FLORA_BR : grey, centre);
        }
        else line (g, title, area, juce::jmin (heading, float (area.getHeight() - 1)), tint, centre);
        // The row is headed "アプリ" in Japanese; "選択中のアプリ" is only the stand-in for a missing name (H728).
        const auto appRow = i18n::current() == i18n::Language::japanese ? tr ("App") : tr ("Selected app");
        const auto step = [&, handedOff = handedOff, deficit = deficit, peak = peak] (const juce::String& caption, const juce::String& value,
                               bool done, bool focus, bool caution, bool progressing = false) {
            auto row = steps.removeFromTop (rowH);
            const auto accent = caution ? COL_COPPER : COL_SPECTRUM_DELTA;
            g.setColour (focus ? BG.interpolatedWith (accent, .09f) : BG);
            g.fillRoundedRectangle (row.toFloat(), 4.f);
            g.setColour (COL_MUTED.withAlpha (.45f)); g.fillRect (row.removeFromTop (1));
            auto pairs = row.reduced (wide ? 10 : 2, 0);
            const bool amount = (deficit || peak || handedOff || showsAmount) && value == level;
            const bool matchHint = previousMatchHint != nullptr && value == level;
            const auto iconWidth = large ? 40 : wide ? 32 : 20;
            const auto size = amount && ! wide ? 14.f : label;
            const auto widthFor = [&] (const juce::String& text, float height) {
                const auto font = labelFont (displayTextFont (text, presentationContext, typography::TextRole::body,
                    typography::Composition::information, pairs.toFloat()), height);
                return juce::roundToInt (std::ceil (text_style::shownWidth (font, text))) + 4;
            };
            // Reserve the status on the right before the selected APP's
            // potentially unbounded name takes space on the left.
            const auto rightRoom = juce::jmin (widthFor (value, size),
                juce::jmax (0, pairs.getWidth() - iconWidth
                    - (caption == appRow ? widthFor (caption, label) : 12)));
            const auto high = pairs.getWidth() - rightRoom;
            const auto low = juce::jmin (high, iconWidth + widthFor (caption, label));
            const auto preferred = large ? 300 : wide ? 214 : pairs.getWidth() / 2;
            auto left = pairs.removeFromLeft (juce::jlimit (low, high, preferred));
            auto iconArea = left.removeFromLeft (iconWidth);
            const auto c = iconArea.getCentre().toFloat();
            const float r = float (juce::jmin (rowH, iconArea.getWidth())) * .29f;
            g.setColour (done || focus || progressing ? accent : COL_MUTED);
            if (done)
            {
                juce::Path tick;
                tick.startNewSubPath (c.x - r * .7f, c.y); tick.lineTo (c.x - r * .15f, c.y + r * .5f);
                tick.lineTo (c.x + r * .8f, c.y - r * .5f);
                g.strokePath (tick, juce::PathStrokeType (wide ? 2.1f : 1.5f));
            }
            else
            {
                g.drawEllipse (c.x - r, c.y - r, r * 2, r * 2, 1.f);
                if (focus || progressing) g.fillEllipse (c.x - r * .5f, c.y - r * .5f, r, r);
            }
            line (g, caption, left, label, focus ? ice : grey, juce::Justification::centredLeft);
            line (g, value, pairs, size, done || focus || progressing ? COL_NORMAL : grey,
                  juce::Justification::centredRight);
        };
        const auto input = [&] (bool present, bool appSide) {
            if (! live) return tr ("Input unconfirmed");
            const int ticks = appSide ? state.appTicks : state.dawTicks;
            const bool silentDaw = ! appSide && ! present && dawPlayback != app_compare::DawPlaybackView::stopped;
            const bool asked = ! present && (appSide ? rows.appNext : rows.dawNext);
            if (matching() && ticks > 0 && ticks <= 100 && ! (silentDaw && ticks < 100) && ! (asked && ticks == 100)) // more to collect, and no sound to do it with
                return tr (present ? "Received" : "Collected") + "  " // 何の割合かを 1 語で言う（音量合わせに集めた分）。
                    + tr ("for match %1%").replace ("%1", juce::String (ticks));
            if (present) return tr ("Received");
            if (state.rematchWaitsForDaw && ! appSide) return playDaw;
            if (silentDaw)
                return tr (app_compare::dawWithoutSoundKey (dawPlayback)); // 再生しているかと、音が在るかを分けて言う。
            if (appSide)
                if (const auto* receipt = app_compare::noCurrentAppLevel (live, state.awaitingAOutput, state.generation, state.appFrameReceived, present))
                    return tr (receipt);
            if (ready && appSide)
                return wide ? tr ("Play the selected app") : tr ("Not yet");
            if (matching() || (ready && dawSide))
                return wide && (! appSide || ready || asksApp()) ? (appSide ? tr ("Play the selected app") : playDaw) : tr ("Not yet");
            return tr ("No input");
        };
        step (appRow, name, true, false, false);
        // Receiving audio is not finishing the side's 100 accepted intervals.
        step (named ("%1 audio"), input (signal, true), appDone || (ready && signal && state.appTicks == 100),
              state.phase == Phase::matching ? rows.appNext : ! signal && live && ! dawSide, false,
              matching() && signal && ! appDone);
        step (tr ("DAW audio"), input (dawInput, false), dawDone || (ready && dawInput && state.dawTicks == 100),
              state.phase == Phase::matching ? rows.dawNext : ! dawInput && (! live || dawSide || state.rematchWaitsForDaw), false,
              matching() && dawInput && ! dawDone);
        const bool caution = (! rematching && limited) || deficit || handedOff;
        step (tr ("Level match"), level, currentMatch && ! caution && ! rematching,
              caution || advancing || state.rematchMeasuring, caution);
    }

    juce::Font lineFont (const juce::String& text, juce::Rectangle<float> box, float size) const
    {
        return labelFont (displayTextFont (text, presentationContext, typography::TextRole::body,
                              typography::Composition::information, box), size);
    }
    int rowsFor (const juce::String& text, int width, float size) const
    {
        const auto font = lineFont (text, { float (width), size * 2.f }, size);
        return text_style::shownWidth (font, text, text_style::LabelPolicy::fixed) > float (width) ? 2 : 1;
    }
    void line (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> box,
               float size, juce::Colour hue, juce::Justification where) const
    {
        if (box.isEmpty() || text.isEmpty()) return;
        g.setFont (labelFont (displayTextFont (text, presentationContext, typography::TextRole::body,
                              typography::Composition::information, box.toFloat()), size));
        g.setColour (hue);
        // A box with room for two rows wraps a long sentence; otherwise it is one row.
        if (rowsFor (text, box.getWidth(), size) > 1 && box.getHeight() >= int (size * 2.f))
            text_style::drawLines (g, text, box, where, 2, text_style::LabelPolicy::fixed);
        else
            text_style::drawText (g, text, box.toFloat(), where, true, text_style::LabelPolicy::fixed);
    }

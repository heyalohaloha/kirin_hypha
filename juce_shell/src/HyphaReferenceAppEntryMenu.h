// Included by HyphaReferenceAppEntry.h: The dropdown routes to the menu; per-item current generation checks.
    AppEndedNotice endedNotice;
    // 最初の選択の中央の「アプリを選ぶ」。押すのは、始める前は APP、選んでいる途中は「別のアプリを選ぶ」と同じ。
    void setupChooseApp()
    {
        chooseApp.setComponentID ("reference-app-choose");
        chooseApp.setExplicitFocusOrder (4);
        chooseApp.setPrimary (true);
        chooseApp.onClick = [this] { send (state.phase == Phase::idle ? Action::choose : Action::change); };
        addChildComponent (chooseApp);
    }
    void placeChooseApp()
    {
        const auto box = firstAppChoiceBounds (getLocalBounds().withBottom (daw.getY()).reduced (3, 1), getWidth());
        chooseApp.setPresentationContext (presentationContext);
        chooseApp.setTitle (i18n::tr ("Choose an app"));
        chooseApp.setDescription (i18n::tr ("Select an app."));
        chooseApp.setTooltip (chooseApp.getDescription());
        chooseApp.setBounds (box);
        chooseApp.setLargeText (getWidth() >= 720 ? 22.0f : getWidth() >= 520 ? 17.0f : 0.0f);
        const bool wasFocused = chooseApp.hasKeyboardFocus (false);
        const bool showChoice = ! box.isEmpty() && offersFirstAppChoice (state, dawPlayback, returningToDaw());
        chooseApp.setVisible (showChoice);
        if (wasFocused && ! showChoice && getPeer() && getPeer()->isFocused()
            && juce::Component::getCurrentlyFocusedComponent() == nullptr)
            for (auto* target : { &app, &daw, &more })
                if (target->isShowing() && target->isEnabled()) { target->grabKeyboardFocus(); break; }
    }
    void menu()
    {
        if (AppEndedNotice::offers (state)) { endedNotice.close (state); return display (endedNotice.presented (state)), void(); }
        if (! active()) return;
        auto items = compareMenuItems (selectedAppName(), mayRematch(), state.twoMix && ! returningToDaw());
        items = withRefusals (items, state, dawPlayback, selectedAppName());
        // The default look draws Japanese as boxes on Windows (12-15 photo); use the shared menu font.
        items.setLookAndFeel (&kirin_popup::opaqueAppearance());
        const auto owner = juce::Component::SafePointer<AppEntry> (this);
        items.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&more),
            [owner, generation = state.generation, pid = state.selectedPid] (int item) {
                if (! owner) return;
                if (! owner->active()) { if (item > 0 && owner->requestUnavailable) owner->requestUnavailable(); return; }
                using Menu = app_compare::CompareMenuAction;
                switch (app_compare::compareMenuAction (owner->state, item, generation, pid))
                {
                    case Menu::matchCurrent:
                        if (owner->requestInPlaceMatch) owner->requestInPlaceMatch (generation, pid);
                        else if (owner->requestUnavailable) owner->requestUnavailable();
                        break;
                    case Menu::chooseDifferent: owner->send (Action::change); break;
                    case Menu::end: owner->send (Action::stop); break;
                    case Menu::none: if (item > 0 && owner->requestUnavailable) owner->requestUnavailable(); break;
                }
            });
    }

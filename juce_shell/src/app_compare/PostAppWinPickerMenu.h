// Included inside PostAppWinProductOwner: the source menu. It selects nothing by itself.
    // The list and the chosen row read alike. The PID leads, so two long names
    // that are cut off at the end can still be told apart.
    static juce::String shownName (const std::vector<WinAppSource>& rows, const WinAppSource& source)
    {
        const bool twice = std::count_if (rows.begin(), rows.end(), [&] (const auto& other)
        { return other.name.compareIgnoreCase (source.name) == 0; }) > 1;
        return (twice ? "(" + juce::String (source.pid) + ") " : juce::String {}) + source.name;
    }

    void promotePreviousChoice (std::vector<WinAppSource>& rows) const
    {
        if (previousChoicePid <= 1 || previousChoiceBirth == 0) return;
        const auto same = [this] (const auto& row)
        { return row.pid == previousChoicePid && row.birth100ns == previousChoiceBirth; };
        if (std::count_if (rows.begin(), rows.end(), same) != 1) return;
        const auto row = std::find_if (rows.begin(), rows.end(), same);
        if (row != rows.end()) std::rotate (rows.begin(), row, std::next (row));
    }

    void rejectReplacement (Reason reason) noexcept
    {
        preview.reset();
        notice = reason;
        noticeUntil = Clock::now() + std::chrono::seconds (5);
    }

    // The app ended while the list was open. As on Mac, the list stays: it is read
    // again and says what happened above itself.
    bool departedNotice = false;

    void startListing() // throws when no thread can start
    {
        finished.store (false);
        sources.clear();
        listingState = WinListState::failed;
        worker = std::thread ([this]
        { ::hypha::nameThisThread ("hypha-app-pick");
            try
            {
                // A first choice must not race recovery for the same session.
                if (recovery.joinable()) recovery.join();
                if (! cancel.load())
                {
                    listingState = fetchCompletedWinAppList (sources, winActiveAppSources);
                }
            }
            catch (...) { sources.clear(); listingState = WinListState::failed; }
            finished.store (true, std::memory_order_release);
        });
        job = Job::listing;
    }

    void listAgainAfterDeparture() noexcept
    {
        selected = {};
        try { startListing(); }
        catch (...) { return fail (Event::sourceClosed); }
        departedNotice = true;
    }

    void listReplacementAgainAfterDeparture() noexcept // the playing comparison is not touched
    {
        const auto failure = PostAppReplacementOffer::failure (preview->list, true);
        preview.reset();
        if (previewReplacement() != Request::accepted) return rejectReplacement (failure);
        departedNotice = true;
    }

    std::shared_ptr<Pick> displaySources (const std::vector<WinAppSource>& rows, juce::Component* anchor)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&appPickerAppearance());
        menu.addSectionHeader (hypha::i18n::tr ("Protected or external audio may be unavailable."));
        if (std::exchange (departedNotice, false))
            menu.addSectionHeader (hypha::i18n::tr ("That app has quit. Choose another app."));
        AppPickerKeyboardChoice keyboard;
        int n = 0;
        for (const auto& source : rows)
        {
            const auto& image = source.pickerIcon;
            const auto identityLabel = shownName (rows, source);
            const auto label = identityLabel + (source.audioSessionActive
                ? juce::String (", ") + hypha::i18n::tr ("Audio session active") : juce::String {});
            keyboard.offer (++n, source.audioSessionActive);
            if (image.isValid()) menu.addItem (n, label, true, false, image);
            else menu.addItem (n, label);
        }
        // Standard enabled menu items retain JUCE's keyboard and AX roles.
        // This positive ID is intentionally out of the source range and
        // follows the ordinary Escape/zero cancellation path.
        menu.addSeparator();
        menu.addItem (n + 1, hypha::i18n::tr ("Cancel"));
        auto result = std::make_shared<Pick>();
        std::weak_ptr<Pick> ticket = result;
        const auto initial = keyboard.highlight();
        // JUCE uses the available display work area for rectangle targets.
        // A one-pixel fallback keeps that layout when the APP control has lost focus.
        const auto point = juce::Desktop::getMousePosition();
        auto options = juce::PopupMenu::Options().withInitiallySelectedItem (initial)
            .withItemThatMustBeVisible (initial)
            .withTargetScreenArea ({ point.x, point.y, 1, 1 })
            .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::upwards);
        if (anchor && anchor->isShowing() && anchor->getPeer() && anchor->getPeer()->isFocused()
            && (anchor->hasKeyboardFocus (false) || juce::Component::getCurrentlyFocusedComponent() == nullptr))
            options = options.withTargetComponent (anchor);
        menu.showMenuAsync (options, [ticket] (int result)
        {
            if (auto current = ticket.lock()) current->item.store (result);
        });
        return result;
    }

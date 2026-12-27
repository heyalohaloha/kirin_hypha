// Included once inside the Observatory View; controller bindings remain message-thread only.
    std::function<bool (const measure_face::ProductRequest&)> onMeasureRequest;
    std::function<std::uint64_t (std::uint64_t)> onLogicAutoPress;
    std::function<void (std::uint64_t, std::uint64_t)> onLogicAutoPressRejected;
    std::function<bool()> signalStillMuted; // the last run still mutes POST (HyphaSignalMuteNotice.h)
    juce::String refusalText (bool automatic) const
    {
        return i18n::tr (signalStillMuted && signalStillMuted() ? "Measurement has not started. POST stays muted."
                                                                : measure_face::MeasureLayout::rejectedRequest (automatic));
    }

    // Bind both product entry points to one currently visible offer. In
    // particular the legacy no-plan menu cannot act on a hidden selection.
    bool canRequestProductStart (bool automatic, std::uint64_t generation, std::uint64_t revision) const
    {
        return onMeasureRequest && onSignalRequest && generation && generation == signalGeneration
            && revision == measureFileModeRevision && ! measureDisclosureBlocked && signalReady && ! measureBusy()
            && observedNextStartBlock (automatic).isEmpty()
            && offerMature (automatic)
            && (automatic ? autoPresented() : measureResponsePresented() && hasSelectedPlan()
                                               && ! selectedSignal().passive());
    }
    void observeRejectedLogicAutoPress (std::uint64_t generation)
    {
        const auto press = onLogicAutoPress ? onLogicAutoPress (generation) : 0;
        if (press && onLogicAutoPressRejected) onLogicAutoPressRejected (press, generation);
    }
    bool requestProductStart (bool automatic, std::uint64_t generation, std::uint64_t revision)
    {
        const auto press = automatic && onLogicAutoPress ? onLogicAutoPress (generation) : 0;
        if (! canRequestProductStart (automatic, generation, revision))
        {
            if (press && onLogicAutoPressRejected) onLogicAutoPressRejected (press, generation);
            return false;
        }
        measure_face::ProductRequest request { generation, revision, automatic, std::nullopt, press };
        if (! automatic) request.signal = selectedSignal();
        signalReady = false;
        refreshPlanControls();
        return onMeasureRequest (request);
    }

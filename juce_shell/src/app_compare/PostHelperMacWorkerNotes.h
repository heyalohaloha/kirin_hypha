// Included inside PostHelperMacWorkerSession (public): an explicit repeat press brings the open chooser forward.
    void requestPickerForeground() noexcept
    {
        if (!controlSessionAuthenticated(epoch) || channel.reportedChoice
            || !verifyRunningPostHelper(channel.admittedChild)) return;
        try {
            if (!pickerForegroundLifetime) pickerForegroundLifetime = std::make_shared<const bool>(true);
            bringPostHelperPickerForward(channel.admittedChild, pickerForegroundLifetime);
        } catch (...) {} // UI-only activation cannot end or authorize the audio route.
    }

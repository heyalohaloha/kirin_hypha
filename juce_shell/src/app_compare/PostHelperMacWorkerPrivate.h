// Included inside PostHelperMacWorkerSession (private, after NativeReadyState): a terminal deadline names its
// stage (PostHelperDeadlineNote.h), and the verified choice is recorded.
    NativeReadyState timedOutNative(const char* stage) noexcept
    {
        noteAppDeadline(stage);
        return unavailable(Event::timedOut); // the same fail-closed timeout
    }
    bool rememberChoice(const PostHelperSelection& report) noexcept
    {
        pickerForegroundLifetime.reset();
        if (!verifyPostHelperMacSource(channel, epoch, report)) return false;
        selectedSource = report;
        selectedDisplayPid = report.pid;
        selectedName = report.displayName; // exact chosen picker row, same epoch and birth
        return true;
    }

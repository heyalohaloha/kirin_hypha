// Included in the ordinary Measure editor; not used by any start predicate.
    measure_face::AutoBodyReturnPresentation autoBodyReturn;

    static auto autoBodyView (const measure_face::AutoSnapshot& s)
    {
        using Tracker = measure_face::AutoBodyReturnPresentation;
        using Stage = measure_face::SessionStage;
        return Tracker::View { s.run, s.revision,
            s.measured != 0 || !s.points.empty() || s.fileToken != 0 || s.stage == Stage::complete,
            s.stage == Stage::preparing || s.stage == Stage::idle,
            Tracker::firstCheck ({ s.status.toRawUTF8(), static_cast<std::size_t> (s.status.getNumBytesAsUTF8()) }),
            measure_face::asksAfterQuiet (measure_face::stepWords (s.status)), s.status.startsWith ("BLOCKED ") };
    }

    void clearAutoBodyReturn() noexcept
    {
        autoBodyReturn.clear();
        measurement.autoBodyIncomplete = false;
    }

    bool observeAutoBodyReturn (const measure_face::AutoSnapshot& next)
    {
        if (!autoPresented()) { clearAutoBodyReturn(); return false; }
        const auto view = autoBodyView (next);
        const auto newlyVisible = autoBodyReturn.observe (measureFileModeRevision, view);
        measurement.autoBodyIncomplete = autoBodyReturn.showing (view);
        return newlyVisible && measurement.autoBodyIncomplete;
    }
    bool autoMeasurementActiveForBackupUi() const noexcept { return measurement.active(); }
    bool autoCurrentResultForBackupUi() const noexcept
    {
        const auto& v = measurement.automatic;
        return measure_face::auto_display::hasCurrentResult (v.run, v.autoObservedRun, v.fileToken, v.measured);
    }

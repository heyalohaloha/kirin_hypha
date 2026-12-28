    const measure_face::AutoSnapshot* currentAutoComparison() const noexcept
    {
        const auto& a = measurement.automatic;
        return autoPresented() && a.stage == measure_face::SessionStage::complete && a.fileToken
            && a.run && a.revision && a.autoObservedRun == a.run && a.interruptedRun != a.run
            && ! measurement.autoBodyIncomplete ? &a : nullptr;
    }

// Included by PluginProcessor.h: Reference and Work transport members inside processor.
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    hypha::pre_display::ClockTap preDisplayClock;
    std::unique_ptr<hypha::pre_display::Controller> preDisplayController;
    std::unique_ptr<hypha::capture::WorkAttachmentController> captureWorkAttachmentController;
#endif
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    juce::String referenceRuntimeId { juce::Uuid().toDashedString() };
    void createReferenceAuditionController();
    hypha::CaptureStateNotification captureStateNotification{[this]{ updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true)); }};
    std::shared_ptr<hypha::reference_audition::ReferenceComparisonController> referenceAuditionController;
   #endif
    void configureReferenceAudition();
    void configureWorkTransports();

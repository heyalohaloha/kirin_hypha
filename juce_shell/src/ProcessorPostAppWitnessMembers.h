// Included inside the APP-enabled Mac and Windows POST processor class.
    hypha::app_compare::RefOutput::NativeWrite appNativeWrite;
    hypha::app_compare::PostAppReturnReceipt postAppOutputWitness;
    std::uint64_t localDawGeneration = 0;
    mutable hypha::app_compare::PostAppIdleWait postAppIdleWait;
    hypha::app_compare::PostAppNativeAuditionWitness postAppNativeAudition;
    hypha::app_compare::PostAppLocalDawWitness postAppLocalDawWitness;
    std::atomic<std::uint64_t> postAppReturnRequested {0}, postAppReturnAfterCallback {0};
    mutable hypha::app_compare::DirectLevelHistory directLevelHistory;
    mutable hypha::app_compare::PostAppOutputHold postAppOutputHold; // message thread
    void bindPostAppReturn (std::uint64_t) noexcept;
    void refreshPostAppReturn (const hypha::app_compare::PostAppSnapshot&) noexcept;
    hypha::app_compare::PostAppHostFacts currentPostAppHostFacts() const noexcept;

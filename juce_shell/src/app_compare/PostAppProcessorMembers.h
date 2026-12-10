// Class-scope declarations included by PluginProcessor.h; not a standalone header.
#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::app_compare::RefOutput appRefOutput {true};
 #if defined (__APPLE__)
    void noteHostBlockWithoutPostAppOutput() noexcept;
    std::unique_ptr<hypha::app_compare::PostHelperProcessorPort> postAppPort;
  #if defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
    bool postAppMountAttempted = false; // message thread only
  #endif
    std::atomic<std::uint64_t> postAppReturnRequested {0}, postAppReturnObserved {0};
    std::atomic<std::uint64_t> postAppReturnCallback {0}, postAppReturnAfterCallback {0};
 #endif
#endif

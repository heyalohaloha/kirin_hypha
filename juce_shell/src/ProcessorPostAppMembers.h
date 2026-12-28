// Included inside KirinHyphaProcessorBase; membership and guards are unchanged.
#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::app_compare::RefOutput appRefOutput {true};
 #if (defined (__APPLE__) || defined (_WIN32))
    void noteHostBlockWithoutPostAppOutput (bool silent = false) noexcept;
    std::unique_ptr<hypha::app_compare::PostHelperProcessorPort> postAppPort;
  #if defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
    bool postAppMountAttempted = false; // message thread only
  #endif
    #include "ProcessorPostAppWitnessMembers.h"
 #endif
#endif

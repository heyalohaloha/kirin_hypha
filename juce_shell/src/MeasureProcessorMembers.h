// Included inside the processor class. POST owns the non-RT display.
#if ! KIRIN_HYPHA_PRE_DISPLAY
    bool measureDisplayOwnerInitialised = false; // non-RT POST service only
    KirinMeasureDisplayOwner* measureDisplayOwner = nullptr;
#endif

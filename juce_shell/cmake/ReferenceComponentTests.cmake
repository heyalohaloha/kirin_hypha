# Register before NativeStorageGuard.cmake so both tests receive storage/path fixtures.
add_test(NAME kirin_reference_audition_component
    COMMAND KirinReferenceAuditionComponentTests)
add_test(NAME kirin_reference_low_rate
    COMMAND KirinReferenceAuditionComponentTests --reference-low-rate-only)
add_test(NAME kirin_reference_change_notes_ui
    COMMAND KirinReferenceAuditionComponentTests --change-notes-ui-only)
set_tests_properties(kirin_reference_change_notes_ui PROPERTIES
    TIMEOUT 120 LABELS "reference;change-notes;ui")
add_test(NAME kirin_reference_b_publication_readout
    COMMAND KirinReferenceAuditionComponentTests --b-publication-readout-only)
set_tests_properties(kirin_reference_b_publication_readout PROPERTIES
    TIMEOUT 120 LABELS "reference;ui")
add_test(NAME kirin_reference_version_outside_wait_ui
    COMMAND KirinReferenceAuditionComponentTests --reference-version-outside-wait-only)

add_test(NAME kirin_reference_stall_next_step
    COMMAND KirinReferenceAuditionComponentTests --reference-stall-only)

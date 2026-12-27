target_sources(KirinReferenceAuditionRuntimeTests PRIVATE tests/reference_b_switch_test.cpp)
add_test(NAME kirin_reference_b_switch COMMAND KirinReferenceAuditionRuntimeTests --b-switch-only)

add_test(NAME kirin_reference_change_notes COMMAND KirinReferenceAuditionRuntimeTests --change-notes-only)
set_tests_properties(kirin_reference_change_notes PROPERTIES TIMEOUT 180)

add_test(NAME kirin_reference_abcv_roles COMMAND KirinReferenceAuditionRuntimeTests --roles-only)
set_tests_properties(kirin_reference_abcv_roles PROPERTIES TIMEOUT 360)

add_test(NAME kirin_reference_whole_song_library COMMAND KirinReferenceAuditionRuntimeTests --whole-song-library-only)
add_test(NAME kirin_reference_pending_fixture_probe COMMAND KirinReferenceAuditionRuntimeTests --pending-only)

if(KIRIN_HYPHA_FOCUSED_WAIT_TESTS)
    foreach(scenario IN ITEMS overwrite missing unchanged replaced finished)
        add_test(NAME kirin_reference_waiting_${scenario}
            COMMAND KirinReferenceAuditionRuntimeTests --waiting-target ${scenario})
    endforeach()
endif()

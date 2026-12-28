#[test]
fn synthetic_clock_policy_and_first_loop_are_portable_not_diagnostic_side_effects() {
    let timing = source_fixture!(include_str!(
        "../../juce_shell/tests/live_compare_timing_product_test.cpp"
    ));
    let fixture = source_fixture!(include_str!(
        "../../juce_shell/tests/LiveTimingFixtureAccess.h"
    ));
    let cmake = source_fixture!(include_str!("../../juce_shell/cmake/LocalBlind.cmake"));
    assert!(timing.contains("LiveTimingFixtureAccess::configureStudioProClock (*instance)"));
    assert!(timing.contains("LiveTimingFixtureAccess::initialObservationRequested (*post)"));
    assert!(!timing.contains("#if defined (KIRIN_HYPHA_TIMING_PRODUCT_DIAGNOSTIC)"));
    assert!(fixture.contains("hypha::live_compare_clock_policy::classify ("));
    assert!(fixture.contains("configureVst3Clock (processor, \"Studio Pro\", \"8.1.2.113407\")"));
    assert!(
        fixture.contains("! hypha::live_compare::certifiedVst3Analysis (certificate.authority)")
    );
    assert!(fixture.contains("processor.liveCompare.blind.command()"));
    assert!(cmake.contains("add_test(NAME kirin_live_initial_loop_product"));
    let start = cmake
        .find("add_test(NAME kirin_live_initial_loop_product")
        .unwrap();
    let preceding = &cmake[..start];
    assert!(!preceding[preceding
        .rfind("set_tests_properties(kirin_live_timing_product")
        .unwrap()..]
        .contains("if(KIRIN_HYPHA_TIMING_PRODUCT_DIAGNOSTIC)"));
}

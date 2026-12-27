import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const src = (file) => readFileSync(new URL('../' + file, import.meta.url), 'utf8');
const cases = [['auto_result_heading','KirinIsolatedAutoResultHeading','AutoResultHeadingReview'],['app_display_name_line','KirinIsolatedAppDisplayNameLine','ReferenceAppDisplayNameLine'],['vu49_projection','KirinIsolatedVu49BoundWorkerProjection','Vu49BoundWorkerProjection'],['saved_disconnect_flag','KirinIsolatedSavedDisconnectFlag','SavedDisconnectFlag'],['stopped_pilot_receive_v2','KirinIsolatedProductStoppedPilotReceiveV2','ProductStoppedPilotReceiveV2'],['stopped_pilot_handoff_v2','KirinIsolatedProductStoppedPilotAuthorizedHandoffV2','ProductStoppedPilotAuthorizedHandoffV2'],['held_format_timer','KirinIsolatedHeldFormatTimerResources','HeldFormatTimerResources']];
const cmake = src('juce_shell/CMakeLists.txt');
const workflow = src('.github/workflows/ci.yml');
const release = src('scripts/test_release_source.sh');

test('all four portable contracts are built once and keep Release assertions on both compilers', () => {
  const helper = cmake.split('function(kirin_add_isolated_assert_contract')[1]?.split('endfunction()')[0];
  assert.ok(helper);
  for (const literal of ['PRIVATE cxx_std_17','if(MSVC)','PRIVATE /UNDEBUG','PRIVATE -UNDEBUG','add_test(NAME ${case} COMMAND ${target})'])
    assert.ok(helper.includes(literal), literal);
  for (const [name,target,source] of cases) {
    assert.equal(cmake.split('kirin_add_isolated_assert_contract(kirin_isolated_' + name + ' ' + target + ' ' + source + ')').length - 1, 1);
    assert.match(src('juce_shell/tests/isolated/' + source + '.cpp'), /#include <cassert>/);
    assert.ok(release.includes('  ' + target + '\n'));
  }
});

test('all four portable contracts are selected on Windows/macOS, not counted as new real-host results', () => {
  const mac = workflow.split('name: Check isolated REAPER rate and VU delay on macOS')[1].split('- name:')[0];
  const win = workflow.split('name: Check isolated REAPER rate and VU delay on Windows')[1].split('- name:')[0];
  const macPattern = new RegExp(mac.match(/-R '([^']+)'/)[1]);
  const winPattern = new RegExp(win.match(/\$pattern = '([^']+)'/)[1]);
  const sourcePattern = new RegExp(release.match(/kirin_isolated_\(([^)]+)\)\)\$"/)[0].slice(0,-3) + '$');
  for (const [name] of cases) {
    const ctest = 'kirin_isolated_' + name;
    assert.ok(macPattern.test(ctest));
    assert.ok(winPattern.test(ctest) && win.includes("'" + ctest + "'"));
    assert.ok(sourcePattern.test(ctest));
  }
  assert.match(win, /\$resolved\.Count -ne 1/);
  assert.match(win, /DISABLED/);
  assert.match(win, /--no-tests=error[\s\S]+?\$LASTEXITCODE/);
  assert.match(release, /JUCE_TEST_COUNT=580/);
  assert.match(release, /JUCE_TEST_COUNT=626/);
});

test('additional ordinary native contracts each have a specific build and both runner routes', () => {
  const added = [["LiveCompareFreshPeakTest.cpp", "KirinIsolatedLiveCompareFreshPeak", "kirin_isolated_live_compare_fresh_peak"], ["ReferenceMatchBasisTest.cpp", "KirinIsolatedReferenceMatchBasis", "kirin_isolated_reference_match_basis"], ["SpectrumProbeSupportTest.cpp", "KirinIsolatedSpectrumProbeSupport", "kirin_isolated_spectrum_probe_support"], ["playback_host_observation_test.cpp", "KirinIsolatedPlaybackHostObservation", "kirin_isolated_playback_host_observation"], ["time_latest_value_run_focus_test.cpp", "KirinIsolatedTimeLatestRunFocus", "kirin_isolated_time_latest_run_focus"], ["PlaybackIngressOwnerContract.cpp", "KirinIsolatedPlaybackIngressOwner", "kirin_isolated_playback_ingress_owner"], ["isolated/VuFrameCadence.cpp", "KirinIsolatedVuFrameCadence", "kirin_isolated_vu_frame_cadence"], ["isolated/MeasureCompactInventory.cpp", "KirinIsolatedMeasureCompactInventory", "kirin_isolated_measure_compact_inventory"]];
  const mac = workflow.split('name: Check isolated REAPER rate and VU delay on macOS')[1].split('- name:')[0];
  const win = workflow.split('name: Check isolated REAPER rate and VU delay on Windows')[1].split('- name:')[0];
  const m = new RegExp(mac.match(/-R '([^']+)'/)[1]);
  const w = new RegExp(win.match(/\$pattern = '([^']+)'/)[1]);
  const rel = new RegExp(release.match(/kirin_isolated_\(([^)]+)\)\)\$"/)[0].slice(0,-3) + '$');
  for (const [file, target, name] of added) {
    assert.ok(cmake.includes(target) && cmake.includes(name));
    assert.match(src('juce_shell/tests/' + file), /int\s+main\s*\(/);
    assert.ok(rel.test(name) && m.test(name) && w.test(name) && win.includes("'" + name + "'"));
    assert.equal(release.split('  ' + target + '\n').length - 1, 1);
  }
});

test('N922 existing native and source checks are explicitly in both platform inventories', () => {
  const added = [["PostAppReceiptTextTest.cpp", "KirinIsolatedPostAppCurrentLevelText", "kirin_isolated_post_app_current_level_text"], ["isolated/BlindRevealedGainOrder.cpp", "KirinIsolatedBlindRevealedGainOrder", "kirin_isolated_blind_revealed_gain_order"], ["isolated/StoppedTimeHistory.cpp", "KirinIsolatedStoppedTimeHistory", "kirin_isolated_stopped_time_history"], ["isolated/MeasureAdmissionFeedback.cpp", "KirinIsolatedMeasureStopReasonFeedback", "kirin_isolated_measure_stop_reason_feedback"], ["isolated/ReaperDirectSend.cpp", "KirinIsolatedReaperDirectSend", "kirin_isolated_reaper_direct_send"], ["isolated/ReaperStoppedHostAlias.cpp", "KirinIsolatedReaperStoppedHostAlias", "kirin_isolated_reaper_stopped_host_alias"], ["isolated/SonarDiagnosticLabel.cpp", "KirinIsolatedSonarDiagnosticLabel", "kirin_isolated_sonar_diagnostic_label"]];
  const mac = workflow.split('name: Check isolated REAPER rate and VU delay on macOS')[1].split('- name:')[0];
  const win = workflow.split('name: Check isolated REAPER rate and VU delay on Windows')[1].split('- name:')[0];
  const m = new RegExp(mac.match(/-R '([^']+)'/)[1]);
  const w = new RegExp(win.match(/\$pattern = '([^']+)'/)[1]);
  const rel = new RegExp(release.match(/kirin_isolated_\(([^)]+)\)\)\$"/)[0].slice(0,-3) + '$');
  for (const [file,target,name] of added) {
    assert.match(src('juce_shell/tests/'+file), /int\s+main\s*\(/);
    assert.ok(cmake.includes(target) && cmake.includes(name));
    assert.ok(m.test(name) && w.test(name) && rel.test(name));
    assert.equal(release.split('  '+target+'\n').length-1, 1);
    assert.ok(win.includes("'"+name+"'"));
  }
  const light = src('scripts/test_lightweight_contract.sh');
  for (const file of ["scripts/check_app_visible_menu_name.test.mjs", "scripts/check_measure_pending_open_reason.test.mjs", "scripts/check_n862_auto_action_width.test.mjs", "scripts/check_n869_stopped_help_and_blind_layout.test.mjs", "scripts/measure_auto_menu_source.test.mjs", "scripts/measure_stopped_setup_guidance.test.mjs", "scripts/meter_material_wiring.test.mjs"]) {
    assert.ok(light.includes(file));
    assert.ok(workflow.includes(file));
  }
});

test('ordinary Windows PRE and POST compile the explicit Cubase observation dependency', () => {
  const cmake = src('juce_shell/CMakeLists.txt');
  const addPlugin = cmake.match(/^function\(add_kirin_plugin TARGET[\s\S]*?^endfunction\(\)/m)?.[0];
  assert.ok(addPlugin);
  assert.match(cmake, /elseif\(WIN32\)\s+set\(KIRIN_PLUGIN_FORMATS VST3\)/);
  assert.match(cmake, /option\(KIRIN_HYPHA_U07Q [^\n]+ OFF\)/);
  assert.match(addPlugin, /FORMATS \$\{KIRIN_PLUGIN_FORMATS\}/);
  assert.match(addPlugin, /include\(cmake\/ProductSignal\.cmake\)/);
  for (const role of ['PRE', 'POST'])
    assert.match(cmake, new RegExp('^add_kirin_plugin\\(KirinHypha' + role + '\\s', 'm'));
  assert.match(src('juce_shell/cmake/ProductSignal.cmake'),
    /^if\(NOT KIRIN_HYPHA_U07Q\)\s+target_sources\(\$\{TARGET\} PRIVATE[\s\S]*?src\/signal\/ProductController\.cpp/);
  const signal = 'juce_shell/src/signal/';
  const controller = src(signal + 'ProductController.cpp');
  const preamble = controller.split(/^\s*#\s*if/m)[0];
  assert.match(preamble, /^\s*#include "AdmissionObservationStages\.h"/m,
    'the controller must own this dependency, not inherit it from another header');
  assert.match(controller, /^\s*#include "ProductControllerObserve\.h"/m);
  assert.match(src(signal + 'AdmissionObservationStages.h'),
    /constexpr const char\* cubaseGeometryWaitReason \(bool nativeClock\) noexcept/);
  assert.match(src(signal + 'ProductControllerObserve.h'),
    /#if JUCE_WINDOWS\s+if \(isCubaseStoppedRenderHost \(h\) && ! confirmedFrames\)[\s\S]*?reason = cubaseGeometryWaitReason \(h\.clockSource == 1\);/);
});

test("all portable isolated CMake registrations have build targets and three exact selectors", () => {
  const records = new Map();
  const record = (name, target) => {
    assert.equal(records.has(name), false, name + " duplicate CMake registration");
    records.set(name, target);
  };
  for (const m of cmake.matchAll(/^\s*kirin_add_isolated_assert_contract\((kirin_isolated_\w+) (\w+) \w+\)/gm))
    record(m[1], m[2]);
  for (const m of cmake.matchAll(/^\s*add_test\(NAME (kirin_isolated_\w+)\s+COMMAND (?:\$\{CMAKE_COMMAND\}\s+-DPROGRAM=\$<TARGET_FILE:)?(Kirin\w+)/gm))
    record(m[1], m[2]);
  assert.equal(records.size, 59);
  const mac = workflow.split("name: Check isolated REAPER rate and VU delay on macOS")[1].split("- name:")[0];
  const win = workflow.split("name: Check isolated REAPER rate and VU delay on Windows")[1].split("- name:")[0];
  const macPattern = new RegExp(mac.match(/-R '([^']+)'/)[1]);
  const winPattern = new RegExp(win.match(/\$pattern = '([^']+)'/)[1]);
  const releasePattern = new RegExp(release.match(/kirin_isolated_\(([^)]+)\)\)\$"/)[0].slice(0, -3) + "$");
  const expectedNames = [...win.matchAll(/'(kirin_isolated_\w+)'/g)].map((m) => m[1]);
  assert.deepEqual(expectedNames.slice().sort(), [...records.keys()].sort());
  for (const [name, target] of records) {
    for (const [platform, pattern] of [["Mac", macPattern], ["Windows", winPattern], ["release source", releasePattern]]) {
      assert.ok(pattern.test(name), platform + " omitted " + name);
      assert.equal(pattern.test(name + "_invented"), false);
    }
    assert.equal(release.split("  " + target + "\n").length - 1, 1, target);
  }
  const support = src("juce_shell/cmake/NativePathBudget.cmake");
  assert.match(support, /FIXTURES_REQUIRED kirin_path_budget/);
  assert.match(support, /KIRIN_HYPHA_PATH_BUDGET_ROOT/);
  const preflight = src("juce_shell/cmake/NativeTestTargets.cmake");
  assert.match(preflight, /add_dependencies\(KirinNativeTests \$\{target\}\)/);
  assert.match(preflight, /add_custom_target\(KirinWindowsPreflight\s+DEPENDS KirinNativeTests/);
});

test('single-output REAPER checks keep assertions active and run with the other isolated tests', () => {
  const name = 'kirin_isolated_reaper_sole_way_out';
  const target = 'KirinIsolatedReaperSoleWayOut';
  const cpp = src('juce_shell/tests/isolated/ReaperSoleWayOut.cpp');
  assert.match(cpp, /#undef NDEBUG\s+#include <cassert>/);
  assert.ok(cmake.includes('kirin_add_isolated_assert_contract(' + name + ' ' + target + ' ReaperSoleWayOut)'));
  assert.ok(cmake.includes('target_link_libraries(' + target + ' PRIVATE juce::juce_core)'));
  assert.equal(release.split('  ' + target + '\n').length - 1, 1);
  assert.equal([...release.matchAll(/\breaper_sole_way_out\b/g)].length, 1);
  assert.equal([...workflow.matchAll(/\breaper_sole_way_out\b/g)].length, 2);
  assert.equal(workflow.split("'" + name + "'").length - 1, 1);
});

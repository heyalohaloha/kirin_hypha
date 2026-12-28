import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { checkBuildTargets } from './check_native_build_targets.mjs';
import { checkCompileSharing } from './check_native_compile_sharing.mjs';

const read = file => readFileSync(new URL(`../${file}`, import.meta.url), 'utf8');
const ci = read('.github/workflows/ci.yml');

function phaseInventory(workflow) {
  const body = workflow.split('  release-source:\n')[1]?.split('  test:\n')[0];
  assert.ok(body, 'parallel release source job missing');
  assert.match(body, /fail-fast: false/);
  // Phases depend only on the change scope, never on each other.
  assert.deepEqual(body.match(/^    needs:.*$/gm), ['    needs: [scope]'], 'phases must run independently');
  assert.match(body, /RELEASE_SOURCE_PHASE: \$\{\{ matrix\.phase }}/);
  assert.match(body, /bash scripts\/test_release_source\.sh --phase "\$RELEASE_SOURCE_PHASE"/);
  const phases = [...body.matchAll(/^          - phase: (\w+)$/gm)].map(m => m[1]);
  assert.equal(new Set(phases).size, phases.length, 'duplicate phase');
  const aggregate = workflow.split('  test:\n')[1]?.split('  auval-arm64:\n')[0];
  assert.match(aggregate, /name: release source contract \(macos\)/);
  assert.match(aggregate, /needs: \[release-source\]/);
  assert.match(aggregate, /always\(\)/);
  assert.match(aggregate, /RELEASE_SOURCE_RESULT: \$\{\{ needs.release-source.result }}/);
  assert.match(aggregate, /run: test "\$RELEASE_SOURCE_RESULT" = success/);
  return phases;
}

function plan(...args) {
  const result = spawnSync('/bin/bash', ['scripts/test_release_source.sh', ...args], { encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
  return result.stdout.replace(/(kirin-hypha-(?:ui|observatory)-contract-)\d+/g, '$1PID');
}

test('CI phases exactly partition the local release gate command inventory', () => {
  const localPhases = plan('--list-phases').trim().split('\n');
  const phases = phaseInventory(ci);
  assert.deepEqual(phases, localPhases);
  assert.equal(plan('--plan'), phases.map(phase => plan('--phase', phase, '--plan')).join(''));
  const all = plan('--plan');
  for (const needle of ['assert_ignored_count parity 20', 'assert_ignored_count pairing_candidates 6',
    'assert_ignored_count record_auxiliary_cuts 1', 'assert_ignored_count record_loop_wrap 1',
    'assert_ignored_count record_stop_display 1', 'assert_ignored_count pair_common_start 1', 'assert_ignored_count pair_resume_after_bypass 1', 'assert_ignored_count record_pass_end_slots 1', 'assert_ignored_count record_offline_after_loop 1', 'check_ffi_symbols', 'check_native_test_inventory.mjs',
    'check_native_build_targets.mjs', '--repeat until-pass:2']) assert.ok(all.includes(needle), needle);
  assert.doesNotMatch(all, /: PASS/);
  assert.equal((plan('--phase', 'native', '--plan').match(/==> ctest /g) ?? []).length, 3);
  assert.doesNotMatch(plan('--phase', 'native', '--plan'), / -I /);
});

test('release tooling checks every CI phase the local gate defines', async () => {
  const { RELEASE_SOURCE_PHASES } = await import('./ls_release/hypha_release_local.mjs');
  assert.deepEqual(RELEASE_SOURCE_PHASES, plan('--list-phases').trim().split('\n'));
});

test('missing, duplicate and ungated phases fail the partition contract', () => {
  const local = plan('--list-phases').trim().split('\n');
  for (const bad of [ci.replace('          - phase: ffi\n            minutes: 60\n', ''),
    ci.replace('- phase: ffi', '- phase: rust'), ci.replace('needs: [release-source]', 'needs: []'),
    ci.replace('run: test "$RELEASE_SOURCE_RESULT" = success', 'run: true')]) {
    assert.throws(() => assert.deepEqual(phaseInventory(bad), local));
  }
  const unknown = spawnSync('/bin/bash', ['scripts/test_release_source.sh', '--phase', 'missing', '--plan'], { encoding: 'utf8' });
  assert.equal(unknown.status, 2);
  assert.match(unknown.stderr, /unknown release-source phase/);
});

test('Windows builds one aggregate graph before every existing CTest selection', () => {
  const windows = ci.split('  windows-vst3-preflight:\n')[1];
  assert.equal((windows.match(/cmake --build/g) ?? []).length, 1);
  assert.match(windows, /--target KirinWindowsPreflight\s+--parallel \$env:NUMBER_OF_PROCESSORS/);
  assert.ok(windows.indexOf('cmake --build') < windows.indexOf('ctest --test-dir'));
  const aggregate = read('juce_shell/cmake/NativeTestTargets.cmake');
  assert.match(aggregate, /DEPENDS KirinNativeTests KirinHyphaPRE_VST3 KirinHyphaPOST_VST3/);
  assert.match(aggregate, /get_property\(kirin_native_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS\)/);
  assert.match(aggregate, /type STREQUAL "EXECUTABLE" OR type STREQUAL "OBJECT_LIBRARY"/);
  assert.match(aggregate, /add_dependencies\(KirinNativeTests \$\{target}\)/);
});

test('the aggregate target inventory rejects omissions, duplicates and empty inputs', () => {
  assert.deepEqual(checkBuildTargets('First\nSecond\n', ['First']), { built: 2, required: 1 });
  assert.throws(() => checkBuildTargets('First\n', ['Second']), /misses/);
  assert.throws(() => checkBuildTargets('First\nFirst', ['First']), /duplicate/);
  assert.throws(() => checkBuildTargets('First', ['First', 'First']), /duplicate/);
  assert.throws(() => checkBuildTargets('', ['First']), /empty/);
});

test('Windows selects both registered double precision contracts exactly once', () => {
  const windows = ci.split('  windows-vst3-preflight:\n')[1];
  const selections = [...windows.matchAll(/ctest [^\n]+ -R '([^']+)'/g)]
    .map(match => ({ command: match[0], regex: new RegExp(match[1]) }));
  const clock = read('juce_shell/cmake/ProductTestClock.cmake');
  for (const name of ['kirin_double_precision', 'kirin_double_precision_listen']) {
    assert.match(clock, new RegExp(`add_test\\(NAME ${name} COMMAND KirinProcessorWallClockTests `));
    const selected = selections.filter(({ regex }) => regex.test(name));
    assert.equal(selected.length, 1, `${name} must run once on Windows`);
    assert.match(selected[0].command, /--no-tests=error/);
    for (const other of [`${name}_extra`, `prefix_${name}`]) assert.ok(!selected[0].regex.test(other));
  }
  const inventory = windows.split('      - name: Check Windows native build inventory\n')[1]
    .split('      - name: ')[0];
  assert.match(inventory, /\bKirinProcessorWallClockTests\b/);
});

// A hosted runner has no EBU archive, so CI reports a skip there. The strict mode is for the release
// machine that has it: a missing archive must fail, never pass.
test('Path2 full and quick are registered on both CI paths and strict where the archive is required', () => {
  const contract = read('juce_shell/cmake/LocalBlind.cmake');
  const fixture = read('juce_shell/tests/Path2QuickStopProductTest.h');
  const check = read('scripts/test_release_source.sh');
  const win = ci.split('      - name: Validate stopped-result product fixtures (Windows)\n')[1].split('      - name: ')[0];
  const mac = ci.split('      - name: Test shipping source contract\n')[1].split('\n  test:')[0];
  for (const name of ['full', 'quick']) {
    assert.ok(contract.includes('add_test(NAME kirin_path2_' + name + '_post_stopped_ui'));
    assert.ok(win.includes('kirin_path2_' + name + '_post_stopped_ui'));
  }
  assert.ok(win.includes('--no-tests=error') && ! ci.includes('KIRIN_REQUIRE_PATH2_PROOF: '));
  assert.ok(mac.includes('KIRIN_REQUIRE_PATH2_PROOF=1, where a missing archive is a failure'));
  assert.match(check, /kirin_path2_\(full\|quick\)_post_stopped_ui/);
  assert.ok(fixture.indexOf('KIRIN_REQUIRE_PATH2_PROOF') < fixture.indexOf('return 77;'));
  assert.match(fixture, /REQUIRED Path2 proof missing[^\n]+\n\s*return EXIT_FAILURE;/);
});

test('Windows executes—not just builds—the standalone stopped-format transition clock cases', () => {
  const windows = ci.split('  windows-vst3-preflight:\n')[1];
  const name = 'kirin_stopped_format_transition';
  const matching = windows.split('\n').filter(line => line.includes(" -R '^" + name + "$'"));
  assert.equal(matching.length, 1);
  assert.ok(matching[0].includes('--no-tests=error'));
  assert.ok(read('juce_shell/cmake/ProductTestClock.cmake')
    .includes('add_test(NAME ' + name + ' COMMAND KirinProcessorWallClockTests --stopped-format-transition-only)'));
  const driver = read('juce_shell/tests/processor_wall_clock_test.cpp');
  const only = driver.split('if (mode == "--stopped-format-transition-only")')[1].split('return 0;')[0];
  assert.ok(only.includes('verifyStoppedAuBlockedClockStates()') && only.includes('verifyHeldVst3ContinuousClock()'));
});

const tu = (target, file, flags = '') => ({ file, command: `c++ ${flags} -o CMakeFiles/${target}.dir/unit.o -c ${file}` });
const shared = [tu('KirinNativeJuce_common', '/JUCE/modules/juce_core/juce_core.cpp'),
  tu('KirinNativeSources_common', '/juce_shell/src/Component.cpp')];
test('actual compile inventory catches repeated modules/product sources and test flag leakage', () => {
  assert.deepEqual(checkCompileSharing(shared), { sharedModules: 1, sharedSources: 1 });
  for (const file of ['/JUCE/modules/juce_core/juce_core.cpp', '/juce_shell/src/Component.cpp'])
    assert.throws(() => checkCompileSharing([...shared, tu('KirinExampleTests', file)]), /unshared/);
  assert.throws(() => checkCompileSharing([...shared, shared[0]]), /duplicate/);
  assert.throws(() => checkCompileSharing([...shared,
    tu('KirinHyphaPOST', '/juce_shell/src/PluginProcessor.cpp', '-DKIRIN_HYPHA_TEST_WALL_CLOCK=1')]), /shipping/);
  assert.throws(() => checkCompileSharing([...shared,
    tu('KirinNativeTestProcessor', '/juce_shell/src/PluginProcessor.cpp')]), /lost/);
  checkCompileSharing([...shared,
    tu('KirinNativeTestProcessor', '/juce_shell/src/PluginProcessor.cpp', '-DKIRIN_HYPHA_TEST_WALL_CLOCK=1'),
    tu('KirinNativeSources_hook', '/juce_shell/src/Component.cpp', '-DTEST_HOOK=1')]);
});

test('shared native libraries retain definitions and keep JUCE sources private', () => {
  const source = read('juce_shell/cmake/NativeTestLibraries.cmake');
  assert.match(source, /target_link_libraries\(\$\{library} PRIVATE \$\{modules}\)/);
  assert.match(source, /set_property\(TARGET \$\{library} PROPERTY INTERFACE_\$\{property}/);
  assert.match(source, /COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES INCLUDE_DIRECTORIES LINK_LIBRARIES/);
  assert.match(source, /string\(SHA256 profile "\$\{signature}"\)/);
  assert.doesNotMatch(read('juce_shell/cmake/ProductTestClock.cmake'), /--locked -j\d/);
});

test('all native groups run after any group fails, and the phase still fails', () => {
  const source = read('scripts/test_release_source.sh').split('if [[ "$PHASE" == all ]]')[0];
  for (const failingGroup of [0, 1, 2, 3]) {
    const stub = `
PLAN=true
calls=0
run() {
  if [[ "$1" == ctest ]]; then
    calls=$((calls+1))
    echo "GROUP:$calls"
    if [[ "$calls" == ${failingGroup} ]]; then return 7; fi
  fi
  return 0
}
phase_native 1
`;
    const result = spawnSync('/bin/bash', [], { encoding: 'utf8', input: source + stub });
    assert.equal(result.status, failingGroup === 0 ? 0 : 1, result.stderr);
    assert.deepEqual(result.stdout.trim().split('\n'), ['GROUP:1', 'GROUP:2', 'GROUP:3']);
  }
});

test('native shards use the checked stride; Windows test failures do not skip later groups', () => {
  const phases = phaseInventory(ci).filter(p => p.startsWith('native'));
  assert.deepEqual(phases, ['native1', 'native2', 'native3', 'native4']);
  const script = read('scripts/test_release_source.sh');
  assert.match(script, /shard_args=\(-I "\$shard,,4"\)/);
  assert.match(script, /check_native_shards\.mjs.*--shards 4/);
  const windows = ci.split('  windows-vst3-preflight:\n')[1];
  for (const step of windows.split('      - name: ').slice(1)) {
    if (!step.includes('ctest --test-dir')) continue;
    assert.match(step, /if: \$\{\{ !cancelled\(\) && steps\.native-build\.outcome == 'success' }}/);
    assert.doesNotMatch(step, /continue-on-error:/);
  }
  for (const [id, previous] of [['juce-patch', 'ffi-build'], ['native-root', 'juce-patch'], ['native-configure', 'native-root'],
    ['native-fixtures', 'native-configure'], ['native-inventory', 'native-fixtures'], ['native-build', 'native-inventory']]) {
    assert.ok(windows.includes(`id: ${id}\n        if: \${{ !cancelled() && steps.${previous}.outcome == 'success' }}`));
  }
});


test('release checks execute each shared source gate once and include legacy GUI tests', () => {
  const lightweight = spawnSync('/bin/bash', ['scripts/test_lightweight_contract.sh', '--plan'], { encoding: 'utf8' });
  assert.equal(lightweight.status, 0, lightweight.stderr);
  const commands = plan('--phase', 'checks', '--plan') + lightweight.stdout;
  const tokens = commands.split(/\s+/);
  for (const file of ['scripts/check_typography_source.test.mjs', 'scripts/check_typography_source.mjs',
    'scripts/check_screen_text.test.mjs', 'scripts/check_screen_text.mjs',
    'scripts/check_japanese_ui_words.test.mjs', 'scripts/check_japanese_ui_words.mjs',
    'scripts/ls_release/release_source_identity.test.mjs',
    'scripts/provenance/unsigned_qualification.test.mjs', 'scripts/provenance/runtime_guard.test.mjs',
    'scripts/provenance/native_link_evidence.test.mjs', 'scripts/provenance/factory_artifact.test.mjs']) {
    assert.equal(tokens.filter(token => token === file).length, 1, file);
  }
  assert.match(plan('--phase', 'rust', '--plan'), /cargo test -p hypha_pre -p hypha_post -p hypha_gui --locked/);
  assert.match(commands, /cargo clippy -p hypha_pre -p hypha_post -p hypha_gui --all-targets/);
});

import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdirSync, mkdtempSync, writeFileSync, rmSync, readFileSync, appendFileSync, existsSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { checkInventory as rawInventory, checkStorageFixtures, main } from './check_native_test_inventory.mjs';

const tests = (...names) => names.map(name => ({ name, properties: [
  { name: 'FIXTURES_REQUIRED', value: ['kirin_real_storage'] },
] }));
const group = (...names) => ({ tests: tests(...names), expected: names.length });

const fixtures = () => [
  ['kirin_native_storage_guard_setup', 'FIXTURES_SETUP', 'kirin_real_storage'],
  ['kirin_native_storage_guard_cleanup', 'FIXTURES_CLEANUP', 'kirin_real_storage'],
  ['kirin_native_path_budget_setup', 'FIXTURES_SETUP', 'kirin_path_budget'],
  ['kirin_native_path_budget_cleanup', 'FIXTURES_CLEANUP', 'kirin_path_budget'],
].map(([name, property, value]) => ({ name, properties: [{ name: property, value: [value] }] }));
// Selection unit cases add the four real fixture roles; direct registry tests below do not.
function checkInventory(registered, groups, exclusions) {
  const result = rawInventory(registered.length ? [...fixtures(), ...registered] : registered,
    groups.map(g => ({ tests: g.tests.length ? [...fixtures(), ...g.tests] : g.tests,
      expected: Number.isSafeInteger(g.expected) && g.expected > 0 ? g.expected + 4 : g.expected })), exclusions);
  return { registered: result.registered - 4, selected: result.selected - 4, excluded: result.excluded };
}

test('all registered tests are selected across groups, with shared CTest fixtures counted once', () => {
  assert.deepEqual(checkInventory(tests('setup', 'a', 'b', 'cleanup'), [
    group('setup', 'a', 'cleanup'), group('setup', 'b', 'cleanup'),
  ], []), { registered: 4, selected: 4, excluded: 0 });
});

test('a newly registered test fails even when the old selected count still matches', () => {
  assert.throws(() => checkInventory(tests('a', 'new_product'), [group('a')], []), /new_product/);
});

test('an exact exclusion with a reason accounts for a separate benchmark', () => {
  assert.deepEqual(checkInventory(tests('a', 'benchmark'), [group('a')], [
    { name: 'benchmark', reason: 'Requires a controlled performance measurement environment.' },
  ]), { registered: 2, selected: 1, excluded: 1 });
});

test('missing reasons and wildcard exclusions cannot hide tests', () => {
  for (const exclusion of [{ name: 'benchmark' }, { name: 'benchmark', reason: ' ' },
    { name: 'bench.*', reason: 'separate measurement' }]) {
    assert.throws(() => checkInventory(tests('a', 'benchmark'), [group('a')], [exclusion]));
  }
});

test('stale, duplicate and already selected exclusions fail', () => {
  const excluded = { name: 'b', reason: 'separate measurement' };
  assert.throws(() => checkInventory(tests('a'), [group('a')], [excluded]), /stale exclusion/);
  assert.throws(() => checkInventory(tests('a', 'b'), [group('a')], [excluded, excluded]), /duplicate exclusion/);
  assert.throws(() => checkInventory(tests('a', 'b'), [group('a', 'b')], [excluded]), /selected and excluded/);
});

test('zero, off-by-one and noninteger expected counts fail', () => {
  for (const expected of [0, 2, 1.5, NaN]) {
    assert.throws(() => checkInventory(tests('a'), [{ tests: tests('a'), expected }], []), /count/);
  }
});

test('duplicate and unknown selected names fail', () => {
  assert.throws(() => checkInventory(tests('a'), [group('a', 'a')], []), /duplicate/);
  assert.throws(() => checkInventory(tests('a'), [group('b')], []), /not registered/);
  assert.throws(() => checkInventory(tests('a', 'a'), [group('a')], []), /duplicate/);
});

test('disabled selected tests cannot count as coverage', () => {
  const disabled = { ...tests('a')[0], properties: [...tests('a')[0].properties, { name: 'DISABLED', value: true }] };
  assert.throws(() => checkInventory([disabled], [group('a')], []), /disabled/);
});

test('empty or malformed inventories fail closed', () => {
  assert.throws(() => checkInventory([], [group('a')], []), /empty/);
  assert.throws(() => checkInventory(tests('a'), [], []), /groups/);
  assert.throws(() => checkInventory(tests('a'), [group()], []), /empty/);
  assert.throws(() => checkInventory([{}], [group('a')], []), /name/);
  assert.throws(() => checkInventory(tests('a'), [group('a')], {}), /array/);
  assert.throws(() => main([]), /required/);
  assert.throws(() => main(['--unknown']), /unknown/);
});

test('real CTest selection includes fixtures and detects an omitted product without executing it', () => {
  const parent = path.join(process.cwd(), 'target', 'native-inventory-fixtures');
  mkdirSync(parent, { recursive: true });
  const root = mkdtempSync(path.join(parent, 'case-'));
  const checker = fileURLToPath(new URL('./check_native_test_inventory.mjs', import.meta.url));
  try {
    writeFileSync(path.join(root, 'CMakeLists.txt'), `cmake_minimum_required(VERSION 3.20)
project(InventoryFixture NONE)
enable_testing()
add_test(NAME kirin_native_storage_guard_setup COMMAND "/not-executed")
add_test(NAME kirin_native_storage_guard_cleanup COMMAND "/not-executed")
add_test(NAME kirin_native_path_budget_setup COMMAND "/not-executed")
add_test(NAME kirin_native_path_budget_cleanup COMMAND "/not-executed")
set_tests_properties(kirin_native_path_budget_setup PROPERTIES FIXTURES_SETUP kirin_path_budget)
set_tests_properties(kirin_native_path_budget_cleanup PROPERTIES FIXTURES_CLEANUP kirin_path_budget)
add_test(NAME existing COMMAND "/not-executed")
add_test(NAME new_product COMMAND "/not-executed")
set_tests_properties(kirin_native_storage_guard_setup PROPERTIES FIXTURES_SETUP kirin_real_storage)
set_tests_properties(kirin_native_storage_guard_cleanup PROPERTIES FIXTURES_CLEANUP kirin_real_storage)
set_tests_properties(existing new_product PROPERTIES FIXTURES_REQUIRED "kirin_real_storage;kirin_path_budget")
`);
    const build = path.join(root, 'build');
    const configured = spawnSync('cmake', ['-S', root, '-B', build], { encoding: 'utf8' });
    assert.equal(configured.status, 0, configured.stderr);
    const exclusions = path.join(root, 'exclusions.json');
    writeFileSync(exclusions, '[]');
    const run = (count, regex) => spawnSync(process.execPath, [checker, '--build-dir', build,
      '--config', 'Release', '--exclusions', exclusions, '--group', String(count), regex], { encoding: 'utf8' });
    const fixtureOnly = () => spawnSync(process.execPath, [checker, '--fixtures-only', '--build-dir', build, '--config', 'Release'], { encoding: 'utf8' });
    assert.equal(fixtureOnly().status, 0);
    const missed = run(5, '^existing$');
    assert.equal(missed.status, 1);
    assert.match(missed.stderr, /missing from release source inventory:\nnew_product/);
    const fixed = run(6, '^(existing|new_product)$');
    assert.equal(fixed.status, 0, fixed.stderr);
    assert.match(fixed.stdout, /6 registered, 6 selected, 0 reasoned exclusions/);
    const wrongCount = run(2, '^(existing|new_product)$');
    assert.equal(wrongCount.status, 1);
    assert.match(wrongCount.stderr, /count 6 does not match expected 2/);
    writeFileSync(exclusions, '[{"name":"new_product","reason":"separate measurement"}]');
    const excluded = run(5, '^existing$');
    assert.equal(excluded.status, 0, excluded.stderr);
    assert.match(excluded.stdout, /6 registered, 5 selected, 1 reasoned exclusions/);
    // CMake commands are case-insensitive: late ADD_TEST must not escape the final registry check.
    appendFileSync(path.join(root, 'CMakeLists.txt'), '\nADD_TEST(NAME late_added COMMAND "/not-executed")\n');
    assert.equal(spawnSync('cmake', ['-S', root, '-B', build]).status, 0);
    writeFileSync(exclusions, '[]');
    const unguarded = run(7, '^(existing|new_product|late_added)$');
    assert.equal(unguarded.status, 1);
    assert.equal(fixtureOnly().status, 1);
    assert.match(unguarded.stderr, /missing kirin_real_storage fixture: late_added/);
    appendFileSync(path.join(root, 'CMakeLists.txt'),
      'set_tests_properties(late_added PROPERTIES FIXTURES_REQUIRED kirin_real_storage)\n');
    assert.equal(spawnSync('cmake', ['-S', root, '-B', build]).status, 0);
    const guarded = run(7, '^(existing|new_product|late_added)$');
    assert.equal(guarded.status, 0, guarded.stderr);
    assert.equal(fixtureOnly().status, 0);
    appendFileSync(path.join(root, 'CMakeLists.txt'), '\nset_tests_properties(kirin_native_storage_guard_setup PROPERTIES FIXTURES_SETUP \"\" FIXTURES_REQUIRED kirin_real_storage)\n');
    assert.equal(spawnSync('cmake', ['-S', root, '-B', build]).status, 0);
    assert.equal(fixtureOnly().status, 1);

  } finally { rmSync(root, { recursive: true, force: true }); }
});

test('release selection includes the added native contracts, including renamed readability diagnostics', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const selection = new RegExp(source.match(/JUCE_TEST_REGEX='([^']+)'/)[1]);
  const added = ["kirin_measure_file_worker_contract", "kirin_blind_preference_trial", "kirin_reference_balance_alignment", "kirin_reference_balance_overlay", "kirin_reference_balance_approval", "kirin_reference_balance_target_sizes", "kirin_reference_balance_compact_fit", "kirin_reference_balance_follow", "kirin_reference_balance_range_label", "kirin_reference_change_notes_ui", "kirin_reference_metric_series", "kirin_reference_metric_scan", "kirin_reference_metric_job", "kirin_reference_metric_page_reader", "kirin_reference_metric_source_scan", "kirin_metric_needle", "kirin_metric_shared_zero", "kirin_reference_metric_set_runtime", "kirin_metric_face_contract", "kirin_reference_metric_set_source", "kirin_reference_change_notes", "kirin_readability_fixes_visual", "kirin_session_coverage_diagnostic", "kirin_storage_write_guard_startup", "kirin_pre_display_write_guard_startup"];
  for (const name of added) assert.ok(selection.test(name), `release selection omitted ${name}`);
  assert.equal(selection.test('kirin_unregistered_future_contract'), false);
});

test('final registry rejects unguarded, excluded, wrongly typed and invented fixture bodies', () => {
  for (const properties of [undefined, [], [{ name: 'FIXTURES_REQUIRED', value: 'kirin_real_storage' }],
    [{ name: 'FIXTURES_REQUIRED', value: ['other'] }],
    [{ name: 'FIXTURES_SETUP', value: ['invented'] }]]) {
    assert.throws(() => checkStorageFixtures([{ name: 'late_added', properties }]), /late_added/);
  }
  assert.throws(() => checkInventory([...tests('a'), { name: 'benchmark' }], [group('a')],
    [{ name: 'benchmark', reason: 'performance' }]), /missing kirin_real_storage/);
  assert.throws(() => checkStorageFixtures([{ name: 'kirin_native_storage_guard_setup' }]), /missing/);
  checkStorageFixtures([...fixtures(), ...tests('guarded')]);
});


test('initial source phase wait has release selection, build target and updated count', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const selection = new RegExp(source.match(/JUCE_TEST_REGEX='([^']+)'/)[1]);
  for (const name of ['kirin_reference_initial_source_phase_wait',
    'kirin_reference_whole_song_library', 'kirin_reference_pending_fixture_probe'])
    assert.ok(selection.test(name), name);
  const targets = source.match(/JUCE_TEST_TARGETS=\(([\s\S]*?)\n\)/)[1].trim().split(/\s+/);
  assert.equal(targets.filter(name => name === 'KirinInitialSourcePhaseWaitTests').length, 1);
  assert.ok(selection.test('kirin_automatic_pair_contention'));
  for (const scenario of ['manual_retry', 'badge_expired', 'badge_refresh', 'badge_focus'])
    assert.ok(selection.test(`kirin_automatic_pair_${scenario}`), scenario);
  assert.equal(targets.filter(name => name === 'KirinAutomaticPairContentionTests').length, 1);
  assert.match(source, /^JUCE_TEST_COUNT=580$/m);
});


test('Version reattachment has portable policy coverage and Mac runtime cases', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const ci = readFileSync(new URL('../.github/workflows/ci.yml', import.meta.url), 'utf8');
  const cmake = readFileSync(new URL('../juce_shell/cmake/ShellRepairTests.cmake', import.meta.url), 'utf8');
  const policy = 'kirin_reference_version_reattach_intent';
  assert.ok(source.includes(policy) && ci.includes(policy) && cmake.includes(policy));
  for (const name of ['blind-callback-gap-past-end', 'blind-manifest-omission', 'blind-reattach-same', 'blind-reattach-other', 'blind-reattach-expired', 'blind-reattach-retained', 'blind-reattach-closed', 'blind-reattach-read-retry', 'reattach-normal-resume', 'reattach-normal-late', 'reattach-normal-repeat', 'reattach-normal-retained', 'reattach-first-expired', 'reattach-first-closed', 'reattach-next-publication', 'reattach-new-path', 'reattach-copy-blocked', 'reattach-failure-lifetime', 'reattach-stale-proof', 'reattach-reuse-copy', 'reattach-copy-required', 'blind-reattach-end', 'reattach-blocked-reader'])
    assert.ok(source.includes(name) && cmake.includes(name), name);
  assert.match(source, /^  JUCE_TEST_COUNT=626$/m);
});

test('all LISTEN layout shards use fixed CTest count, arguments, timeout and release selectors', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const ci = readFileSync(new URL('../.github/workflows/ci.yml', import.meta.url), 'utf8');
  const sourceRegex = source.match(/JUCE_TEST_REGEX='([^']+)'/)[1];
  const windowsStep = ci.split('kirin_reaper_clock|kirin_reaper_correspondence')[1].split("'")[0];
  const windowsRegex = `^(kirin_reaper_clock|kirin_reaper_correspondence${windowsStep}`;
  const stem = 'kirin_listen_text_layout';
  const expected = new Map([
    [stem, ['--recovery-only']],
    [`${stem}_return_tail`, ['--return-tail-notice-only']],
    [`${stem}_footer`, ['--footer-only']],
    [`${stem}_blind_ui`, ['--blind-ui-only']],
    [`${stem}_blind_image`, ['--blind-image-only']],
    [`${stem}_footer_restore`, ['--footer-restoration-only']],
    ...Array.from({ length: 17 }, (_, n) => [`${stem}_blind_trial_${n}`, ['--blind-trial-layout-only', String(n), '17']]),
    ...Array.from({ length: 12 }, (_, n) => [`${stem}_paint_${n}`, ['--paint-only', String(n), '12']]),
  ]);
  const releaseArgs = source.match(/JUCE_TEST_TARGETS=\(([\s\S]*?)\n\)/)[1].trim().split(/\s+/);
  assert.equal(releaseArgs.filter(target => target === 'KirinListenTextLayoutTests').length, 1);
  assert.match(source, /^JUCE_TEST_COUNT=580$/m);

  const parent = path.join(process.cwd(), 'target', 'native-inventory-fixtures');
  mkdirSync(parent, { recursive: true });
  const root = mkdtempSync(path.join(parent, 'listen-shards-'));
  const cmake = fileURLToPath(new URL('../juce_shell/cmake/ListenTextLayoutTests.cmake', import.meta.url));
  try {
    writeFileSync(path.join(root, 'CMakeLists.txt'), `cmake_minimum_required(VERSION 3.22)
project(ListenLayoutInventoryFixture NONE)
enable_testing()
add_executable(KirinListenTextLayoutTests IMPORTED)
set_target_properties(KirinListenTextLayoutTests PROPERTIES IMPORTED_LOCATION "\${CMAKE_COMMAND}")
include("${cmake}")
`);
    const build = path.join(root, 'build');
    const configured = spawnSync('cmake', ['-S', root, '-B', build], { encoding: 'utf8' });
    assert.equal(configured.status, 0, configured.stderr);
    const inventory = (regex) => {
      const additional = regex ? ['-R', regex] : [];
      const result = spawnSync('ctest', ['--test-dir', build, '--show-only=json-v1', ...additional], { encoding: 'utf8' });
      assert.equal(result.status, 0, result.stderr);
      return JSON.parse(result.stdout).tests;
    };
    const sortedNames = (registered) => registered.map(({ name }) => name).sort();
    for (const selected of [undefined, sourceRegex, windowsRegex])
      assert.deepEqual(sortedNames(inventory(selected)), [...expected.keys()].sort());
    for (const { name, command, properties } of inventory()) {
      assert.deepEqual(command.slice(1), expected.get(name), name);
      assert.equal(properties.find(property => property.name === 'TIMEOUT')?.value, 300, name);
    }
    for (const selector of [sourceRegex, windowsRegex])
      for (const invalid of ['_blind_trial_17', '_paint_12', '_made_up'])
        assert.equal(new RegExp(selector).test(stem + invalid), false, stem + invalid);
  } finally { rmSync(root, { recursive: true, force: true }); }
});


test('MATCH reentry cases have exact release selection and one native build target', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const selection = new RegExp(source.match(/JUCE_TEST_REGEX='([^']+)'/)[1]);
  const selectionNames = source.match(/JUCE_TEST_REGEX='([^']+)'/)[1].split('|');
  const registration = readFileSync(new URL('../juce_shell/cmake/LocalBlind.cmake', import.meta.url), 'utf8');
  const registered = registration.match(/foreach\(scenario IN ITEMS ([^\n]+)\)\n\s+add_test\(NAME kirin_live_reentry_/)[1].split(/\s+/);
  const exclusions = JSON.parse(readFileSync(new URL('./release_native_test_exclusions.json', import.meta.url), 'utf8'));
  for (const suffix of ['restart', 'compensation']) {
    const scenario = `match-span-${suffix}`;
    const name = `kirin_live_reentry_${scenario}_product`;
    assert.equal(registered.filter(item => item === scenario).length, 1, `CTest registration for ${name}`);
    assert.ok(selection.test(name), `release selection omitted ${name}`);
    assert.equal(selectionNames.filter(item => item === name).length, 1, `expected one exact selection for ${name}`);
    assert.equal(exclusions.some(entry => entry.name === name), false, `release excludes ${name}`);
  }
  assert.equal(selection.test('kirin_live_reentry_match-span-invented_product'), false);
  const targets = source.match(/JUCE_TEST_TARGETS=\(([\s\S]*?)\n\)/)[1].trim().split(/\s+/);
  assert.equal(targets.filter(name => name === 'KirinLiveReentryProductTests').length, 1);
});

test('all four known roles must exist with their own property, even if required is present', () => {
  for (const role of fixtures()) {
    assert.throws(() => checkStorageFixtures(fixtures().filter(t => t.name !== role.name)), /missing required fixture registration/);
    for (const properties of [[], tests('body')[0].properties,
      [{ name: role.properties[0].name, value: ['wrong'] }]]) {
      assert.throws(() => checkStorageFixtures(fixtures().map(t => t.name === role.name ? { ...t, properties } : t)), /known fixture missing/);
    }
  }
  assert.throws(() => checkStorageFixtures([]), /empty/);
  assert.throws(() => main(['--fixtures-only']), /required/);
  assert.throws(() => main(['--fixtures-only', '--build-dir', 'x', '--config', 'Release', '--group', '1', '^a$']), /no selection/);
});

test('merged release contracts have exact selectors and clean-build targets', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const regex = new RegExp(source.match(/JUCE_TEST_REGEX='([^']+)'/)[1]);
  const targets = source.match(/JUCE_TEST_TARGETS=\(([\s\S]*?)\n\)/)[1].trim().split(/\s+/);
  for (const name of ['surround_product_admission_contract', 'b17_live_delta_restart',
    'p07_notice_language_contract', 'p07_notice_footer_contract', 'ui_feedback_link_contract',
    'spectrum_aperture_row', 'reference_preparation_status']) {
    assert.match('kirin_' + name, regex);
    assert.doesNotMatch('kirin_' + name + '_unregistered', regex);
  }
  for (const target of ['KirinSurroundProductAdmissionContractTests',
    'KirinB17LiveDeltaRestartTests', 'KirinUiRenderContractTests']) {
    assert.equal(targets.filter(entry => entry === target).length, 1);
  }
  assert.match(source, /^  -DKIRIN_HYPHA_BUILD_SURROUND_ADMISSION_TEST=ON$/m);
});

test('Darwin selects and builds the one registered APP helper smoke body', () => {
  const source = readFileSync(new URL('./test_release_source.sh', import.meta.url), 'utf8');
  const target = readFileSync(new URL('../juce_shell/tools/app_compare_mac/HelperTarget.cmake', import.meta.url), 'utf8');
  const base = source.match(/JUCE_TEST_REGEX='([^']+)'/)[1];
  const darwin = source.match(/if \[\[ "\$\(uname -s\)" == "Darwin" \]\]; then\n( +JUCE_TEST_REGEX="\$\{JUCE_TEST_REGEX:[^\n]+\n[\s\S]*?)\nfi/)[1];
  const addition = darwin.match(/^  JUCE_TEST_REGEX="\$\{JUCE_TEST_REGEX:[^}]+\}([^"]+)"$/m)[1];
  const portable = new RegExp(base);
  const selected = new RegExp(base.slice(0, -2) + addition.replace('\\$', '$'));
  const smoke = 'hypha_app_helper_synthetic_smoke';
  assert.equal(portable.test(smoke), false);
  assert.equal(selected.test(smoke), true);
  assert.equal(selected.test(smoke + '_invented'), false);
  const darwinTargets = [...darwin.matchAll(/^  JUCE_TEST_TARGETS\+=\(([^)]*)\)/gm)]
    .flatMap(match => match[1].trim().split(/\s+/));
  for (const name of ['hypha_app_helper', 'KirinMacAppPickerAccessibilityTests'])
    assert.equal(darwinTargets.filter(target => target === name).length, 1, name);
  assert.match(darwin, /kirin_mac_app_picker_accessibility/);
  assert.match(darwin, /^  JUCE_TEST_COUNT=626$/m);
  assert.match(target, /^if\(APPLE AND NOT TARGET hypha_app_helper\)$/m);
  assert.match(target, /add_test\(NAME hypha_app_helper_synthetic_smoke\s+COMMAND \$<TARGET_FILE:hypha_app_helper> --synthetic-smoke\)/);
});

test('Darwin APP helper keeps the JUCE shell on its CXX visibility settings', () => {
  const read = file => readFileSync(new URL('../juce_shell/' + file, import.meta.url), 'utf8')
    .replace(/#[^\n]*/g, '');
  const shell = read('CMakeLists.txt');
  const helper = read('tools/app_compare_mac/HelperTarget.cmake');
  // A late enable_language also changes the compiler flags for existing .mm sources.
  const enableObjCxx = /\b(?:project|enable_language)\s*\([^)]*\bOBJCXX\b/i;
  assert.doesNotMatch(shell, enableObjCxx);
  assert.doesNotMatch(helper, enableObjCxx);
  // Every CMake file the shell includes (cmake/, tools/) stays on CXX; only the standalone
  // helper project may enable OBJCXX. AppProductTargets.cmake once re-enabled it.
  const root = new URL('../juce_shell/', import.meta.url);
  const included = [];
  for (const dir of ['cmake', 'tools/app_compare_mac']) {
    for (const name of readdirSync(new URL(dir + '/', root))) {
      if (name.endsWith('.cmake')) included.push(dir + '/' + name);
    }
  }
  assert.ok(included.includes('cmake/AppProductTargets.cmake'));
  for (const file of included) assert.doesNotMatch(read(file), enableObjCxx, file);
  assert.match(read('tools/app_compare_mac/CMakeLists.txt'), enableObjCxx);
  for (const language of ['CXX', 'OBJCXX']) {
    assert.match(helper, new RegExp(String.raw`\b${language}_STANDARD\s+17\s+${language}_STANDARD_REQUIRED\s+YES\b`));
  }
});

test('the native aggregate builds late storage and APP executables, including EXCLUDE_FROM_ALL', () => {
  const shell = readFileSync(new URL('../juce_shell/CMakeLists.txt', import.meta.url), 'utf8');
  const aggregateMarker = 'include(cmake/NativeTestTargets.cmake)';
  for (const dependency of ['include(cmake/NativeStorageGuard.cmake)',
    'include(tools/app_compare_mac/HelperTarget.cmake)',
    'add_executable(hypha_app_compare_mac_packet_contract']) {
    assert.ok(shell.includes(dependency) && shell.includes(aggregateMarker)
      && shell.indexOf(dependency) < shell.indexOf(aggregateMarker), dependency);
  }

  const parent = path.join(process.cwd(), 'target', 'native-inventory-fixtures');
  mkdirSync(parent, { recursive: true });
  const root = mkdtempSync(path.join(parent, 'aggregate-'));
  const aggregate = fileURLToPath(new URL('../juce_shell/cmake/NativeTestTargets.cmake', import.meta.url));
  const checker = fileURLToPath(new URL('./check_native_build_targets.mjs', import.meta.url));
  const required = ['KirinStoragePathsTests', 'KirinAtomicFileTests',
    'hypha_app_compare_mac_packet_contract', 'hypha_app_helper'];
  try {
    writeFileSync(path.join(root, 'main.c'), 'int main(void) { return 0; }\n');
    writeFileSync(path.join(root, 'CMakeLists.txt'), `cmake_minimum_required(VERSION 3.20)
project(AggregateFixture C)
add_executable(KirinStoragePathsTests EXCLUDE_FROM_ALL main.c)
add_executable(KirinAtomicFileTests EXCLUDE_FROM_ALL main.c)
add_executable(hypha_app_compare_mac_packet_contract EXCLUDE_FROM_ALL main.c)
add_executable(hypha_app_helper EXCLUDE_FROM_ALL main.c)
add_executable(hypha_unrelated EXCLUDE_FROM_ALL main.c)
include("${aggregate.replaceAll('\\', '/')}")
`);
    const build = path.join(root, 'build');
    const configure = spawnSync('cmake', ['-S', root, '-B', build,
      '-DCMAKE_BUILD_TYPE=Release'], { encoding: 'utf8' });
    assert.equal(configure.status, 0, configure.stderr);
    const checked = spawnSync(process.execPath, [checker, '--build-dir', build,
      '--config', 'Release', '--targets', ...required], { encoding: 'utf8' });
    assert.equal(checked.status, 0, checked.stderr);
    assert.match(checked.stdout, /4 aggregated, 4 required/);
    const built = spawnSync('cmake', ['--build', build, '--config', 'Release',
      '--target', 'KirinNativeTests'], { encoding: 'utf8' });
    assert.equal(built.status, 0, built.stderr);
    const executableIsBuilt = target => [build, path.join(build, 'Release')].some(dir =>
      existsSync(path.join(dir, target + (process.platform === 'win32' ? '.exe' : ''))));
    for (const target of required) assert.ok(executableIsBuilt(target), target);
    assert.equal(executableIsBuilt('hypha_unrelated'), false);
  } finally { rmSync(root, { recursive: true, force: true }); }
});

// This test is source-only; run with --test-name-pattern to exclude CMake fixture tests.
test('post-removal saved contract targets still have exact source paths',()=>{
 const root=new URL('..',import.meta.url);
 const registry=readFileSync(new URL('juce_shell/CMakeLists.txt',root),'utf8');
 for(const name of ['tests/SurroundProductAdmissionContractTest.cpp','tests/output_ownership_test.cpp']) {
  assert.ok(registry.includes(name),name);
  assert.ok(existsSync(new URL('juce_shell/'+name,root)),name);
 }
 assert.doesNotMatch(registry,/tests\/[a-z0-9_]*keep_(?:roster|arm|phase)[a-z0-9_]*\.cpp/);
});


test("N1052 release inventory keeps the renamed nonignored idle Record test separate", () => {
    { const x=readFileSync(new URL("../scripts/test_release_source.sh",import.meta.url),"utf8"); for (const s of ["--test idle_record_notice --locked --features native-test-support -- --test-threads=1"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../.github/workflows/ci.yml",import.meta.url),"utf8"); for (const s of ["scripts/test_release_source.sh --phase \"$RELEASE_SOURCE_PHASE\"", "bash scripts/test_lightweight_contract.sh"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../scripts/test_lightweight_contract.sh",import.meta.url),"utf8"); for (const s of ["scripts/check_native_test_inventory.test.mjs"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../crates/kirin_hypha_ffi/tests/idle_record_notice.rs",import.meta.url),"utf8"); for (const s of ["#![cfg(feature = \"native-test-support\")]", "fn real_idle_record_completion_is_seen_once_and_not_replayed_by_watch_or_reopen()"]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(readFileSync(new URL("../scripts/test_release_source.sh",import.meta.url),"utf8"), /--test idle_record_notice[^\n]*--ignored|assert_ignored_count idle_record_notice/);
    assert.doesNotMatch(readFileSync(new URL("../crates/kirin_hypha_ffi/tests/idle_record_notice.rs",import.meta.url),"utf8"), /#\[ignore(?:\]|\s*=)/);
});

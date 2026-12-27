import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const text = p => readFileSync(new URL(p, import.meta.url), 'utf8');

// Only the finite source selector grammar, never running a release script or CTest.
function names(body) {
  let i = 0;
  const choices = grouped => {
    const alternatives = [];
    let prefix = [''];
    while (i < body.length && body[i] !== ')') {
      const ch = body[i++];
      if (ch === '|') {
        alternatives.push(...prefix);
        prefix = [''];
      } else if (ch === '(') {
        const branch = choices(true);
        prefix = prefix.flatMap(left => branch.map(right => left + right));
      } else {
        assert.match(ch, /^[a-zA-Z0-9_-]$/);
        prefix = prefix.map(word => word + ch);
      }
    }
    if (grouped) assert.equal(body[i++], ')');
    else assert.equal(i, body.length);
    const result = [...alternatives, ...prefix];
    assert.ok(result.every(Boolean), 'empty native name/alternative');
    return result;
  };
  return choices(false);
}

function sourceSelections(sh) {
  const result = [];
  const all = [];
  for (const line of sh.split('\n')) {
    const l = line.trim();
    const base = l.match(/^JUCE_TEST_REGEX='\^\((.+)\)\$'$/);
    const extension = '}-2}|';
    if (base) {
      assert.equal(all.length, 0, 'only one base group');
      all.push(...names(base[1]));
    } else if (l.startsWith('JUCE_TEST_REGEX="') && l.includes(extension)) {
      assert.ok(all.length);
      const apple = line.startsWith('  ');
      assert.equal(apple, result.length === 1, 'platform-specific scope');
      const body = l.slice(l.indexOf(extension) + extension.length);
      const m = body.match(/^(.+)\)\\?\$"$/);
      assert.ok(m, 'selector must remain anchored');
      all.push(...names(m[1]));
    } else if (l.startsWith('JUCE_TEST_COUNT=')) {
      assert.equal(new Set(all).size, all.length, 'duplicate source name');
      result.push({ names: [...all], expected: Number(l.slice(l.indexOf('=') + 1)) });
    }
  }
  assert.equal(result.length, 2);
  return result;
}

const release = text('./test_release_source.sh');
const ci = text('../.github/workflows/ci.yml');
const cmake = text('../juce_shell/CMakeLists.txt');
const isolatedCmake = text('../juce_shell/cmake/IsolatedContracts.cmake');
const workerTest = 'kirin_isolated_paired_clock_worker_handoff';
const miniCmake = /\bkirin_add_isolated_assert_contract\((kirin_isolated_[a-z0-9_]+)\s+(\w+)\s+\w+\)/g;
const directCmake = /\badd_test\(NAME (kirin_isolated_[a-z0-9_]+)\s+COMMAND\s+([^)]*)\)/g;

test('release count pins equal finite, unique common and Apple-only selections', () => {
  const [common, mac] = sourceSelections(release);
  assert.equal(common.expected, common.names.length, 'common source count pin');
  assert.equal(mac.expected, mac.names.length, 'Mac source count pin');
  assert.equal(mac.names.length - common.names.length, 49, 'only the current Apple tail');
  assert.ok(common.names.includes(workerTest), 'common paired clock test');
  assert.ok(mac.names.includes('kirin_mac_app_picker_accessibility'));
  assert.ok(!common.names.includes('kirin_mac_app_picker_accessibility'));
});

test('isolated CI selectors, Windows exact names and fixed CMake registrations agree', () => {
  const [common, mac] = sourceSelections(release);
  const selectors = [...ci.matchAll(/['"]\^(kirin_isolated_\([a-z0-9_|-]+\))\$['"]/g)]
    .map(m => names(m[1]).sort());
  assert.equal(selectors.length, 2, 'one selector per platform');
  const windowsExact = ci.split('\n').find(line => line.includes('foreach ($name in @(') && line.includes(workerTest));
  assert.ok(windowsExact);
  const exactNames = [...windowsExact.matchAll(/'(kirin_isolated_[a-z0-9_]+)'/g)].map(m => m[1]).sort();
  // Contracts registered by file name live in IsolatedContracts.cmake, not in these selectors.
  const byFile = mac.names.filter(n => n.startsWith('kirin_isolated_file_')).sort();
  const lists = [...isolatedCmake.matchAll(/foreach\(source IN ITEMS\s+([\w\s]+?)\)/g)].flatMap(m => m[1].split(/\s+/));
  const single = [...isolatedCmake.matchAll(/^\s*kirin_add_isolated_by_name\((\w+)\)/gm)].map(m => m[1]);
  const listed = [...lists, ...single].map(name => `kirin_isolated_file_${name.toLowerCase()}`);
  assert.deepEqual(byFile, listed.sort(), 'one release name per file contract');
  const expected = common.names.filter(n => n.startsWith('kirin_isolated_') && !byFile.includes(n)).sort();
  assert.deepEqual(selectors[0], expected);
  assert.deepEqual(selectors[1], expected);
  assert.deepEqual(exactNames, expected);
  const registry = [...cmake.matchAll(miniCmake), ...cmake.matchAll(directCmake)].map(m => m[1]);
  for (const name of expected) assert.equal(registry.filter(n => n === name).length, 1, name);
});

test('count audit rejects stale pins and duplicate or malformed alternatives', () => {
  const stale = release.replace(/^(JUCE_TEST_COUNT=)(\d+)$/m, (_, prefix, n) => prefix + (Number(n) - 1));
  const [common] = sourceSelections(stale);
  assert.notEqual(common.expected, common.names.length);
  const duplicate = release.replace("|kirin_path2_(full|quick)_post_stopped_ui)", "|kirin_path2_full_post_stopped_ui|kirin_path2_(full|quick)_post_stopped_ui)");
  assert.throws(() => sourceSelections(duplicate), /duplicate/);
  assert.throws(() => names('kirin_a|kirin_(b|)'), /empty/);
  assert.throws(() => names('kirin_a|kirin_.*'));
});

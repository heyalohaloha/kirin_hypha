import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

// This runs no build, CMake, CTest or shell entry. Source inventory only.
const root = process.env.HN_NATIVE_PLAN_ROOT ?? fileURLToPath(new URL('../',import.meta.url));
const read = p=>readFileSync(root+'/'+p,'utf8');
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

const source = read('scripts/test_release_source.sh');
const ci = read('.github/workflows/ci.yml');
const cmake = read('juce_shell/CMakeLists.txt');
const added = [
 'kirin_measure_recovery_worker_contract','kirin_measure_recovery_worker_independence',
 'kirin_measure_current_terrain_hint','kirin_auto_readonly_delta_chart','kirin_auto_readonly_top_five'
];
const selected = sourceSelections(source);
const pairs = [
    [['KirinMeasureRecoveryWorkerContractTests', added.slice(0,2)], 3],
    [['KirinUiRenderContractTests', added.slice(2)], 6],
];
test('N1649 membership and N1661 pin both stay true, unique, and platform-correct',()=>{
 const [common, mac]=selected;
 for(const name of added) {
    assert.equal(common.names.filter(n=>n===name).length,1,name);
    assert.equal(mac.names.filter(n=>n===name).length,1,name);
 }
 assert.equal(mac.names.length-common.names.length,49);
 assert.equal(common.expected,common.names.length);
 assert.equal(mac.expected,mac.names.length);
 console.log('Release: common '+common.expected+'/'+common.names.length+' Darwin '+mac.expected+'/'+mac.names.length);
});
test('Windows adds exactly five cases across two native entry groups; not the whole CI',()=>{
 const sourceRows=ci.split('\n').filter(l=>l.includes('ctest --test-dir $env:HYPHA_WINDOWS_BUILD_DIR'));
 const groups=sourceRows.filter(l=>added.some(n=>l.includes(n))).map(l=>l.match(/-R '\^\(([^)]+)\)\$'/)?.[1].split('|'));
 assert.deepEqual(groups,[
  ['kirin_measure_file_worker_contract', ...added.slice(0,2)],
  ['kirin_ui_render_contract','kirin_host_identity','kirin_snapshot_abi_contract', ...added.slice(2)]
 ]);
 assert.ok(ci.split('\n').some(l=>/KirinMeasureFileWorkerContractTests\s+KirinMeasureRecoveryWorkerContractTests/.test(l)));
 assert.equal(new Set(groups.flat()).size,9);
});
test('exact CMake registrations and their normal executable entry remain distinct',()=>{
 for(const [[target, list], expected] of pairs) {
  assert.equal(list.length,expected===3?2:3);
  for (const entry of list) {
   assert.equal((cmake.match(new RegExp('add_test\\(NAME '+entry+'\\b','g'))??[]).length,1,entry);
   const start=cmake.indexOf('add_test(NAME '+entry);
   const stanza=cmake.slice(start,start+390).split('\n    add_test')[0];
   assert.ok(stanza.includes(target),stanza);
  }
 }
});

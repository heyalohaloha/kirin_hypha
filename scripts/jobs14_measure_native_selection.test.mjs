import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';

const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const config=read('juce_shell/CMakeLists.txt');
const release=read('scripts/test_release_source.sh');
const windows=read('.github/workflows/ci.yml');
const ui=read('juce_shell/tests/Jobs14MeasureRenderArgv.h');
const cases=[
 ['kirin_measure_recovery_worker_contract','KirinMeasureRecoveryWorkerContractTests',null],
 ['kirin_measure_recovery_worker_independence','KirinMeasureRecoveryWorkerContractTests',null],
 ['kirin_measure_current_terrain_hint','KirinUiRenderContractTests','--measure-current-terrain-only'],
 ['kirin_auto_readonly_delta_chart','KirinUiRenderContractTests','--auto-readonly-delta-chart-only'],
 ['kirin_auto_readonly_top_five','KirinUiRenderContractTests','--auto-readonly-top-five-only']
];
const win=windows.split('\n').filter(line=>line.includes('ctest ') && line.includes('-R '));
const mac=release.split('\n').find(line=>line.startsWith('JUCE_TEST_REGEX='));
test('five ordinary exacts each have one CMake record and a selected Mac/Windows case',()=>{
 for (const [key,exe,option] of cases) {
  assert.equal([...config.matchAll(new RegExp('add_test\\(NAME '+key+'\\b','g'))].length,1);
  assert.equal(mac.match(new RegExp('\\b'+key+'\\b','g')).length,1);
  assert.equal(win.filter(line=>new RegExp('\\b'+key+'\\b').test(line)).length,1);
  assert.ok(release.includes(exe) && windows.includes(exe));
  if (option) {
   assert.ok(config.includes(key+' COMMAND '+exe+' '+option));
   assert.equal(ui.split(option).length,2);
  }
 }
});
test('the selected native release inventory adds five, not a permissive regex or a silent expected count',()=>{
 assert.match(release,/^JUCE_TEST_COUNT=580$/m);
 assert.match(release,/^\s+JUCE_TEST_COUNT=626$/m);
 assert.ok(win.filter(x=>x.includes('kirin_measure_recovery_worker_contract'))[0].includes('--no-tests=error'));
 assert.ok(win.filter(x=>x.includes('kirin_auto_readonly_top_five'))[0].includes('--no-tests=error'));
 assert.match(config,/-DRECOVERY_TEST_CASE=independence/);
});

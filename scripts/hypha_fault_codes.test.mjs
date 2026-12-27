import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('..', import.meta.url));
const src = join(root, 'juce_shell/src');
const read = file => readFileSync(join(src, file), 'utf8');
const catalog = read('HyphaFaultCodes.h');
const rows = [...catalog.matchAll(/^\s*\{ Id::(\w+), "([^"]+)", "([^"]+)", "([^"]+)", "([^"]+)", "([^"]+)" \},$/gm)]
  .map(([, id, code, event, impact, action, recovered]) => ({ id, code, event, impact, action, recovered }));
const ja = new Map([...read('HyphaJapaneseFaultEntries.h').matchAll(/\{ "([^"]+)", u8"([^"]+)" \}/g)]
  .map(([, key, value]) => [key, value]));

test('fault identifiers are unique and consecutive', () => {
  const groups = new Map();
  const ids = catalog.split('enum class Id')[1].split('};')[0].match(/\w+/g).slice(1);
  assert.ok(rows.length > 0 && rows.length <= 32);
  assert.deepEqual(rows.map(row => row.id), ids);
  assert.equal(new Set(ids).size, ids.length);
  for (const row of rows) {
    assert.match(row.code, /^HY-(APP|REF|MEAS|SAVE|LINK|VIEW)-\d{2}$/);
    const [, group, index] = row.code.split('-');
    assert.equal(Number(index), (groups.get(group) ?? 0) + 1, row.code);
    groups.set(group, Number(index));
    for (const key of [row.event, row.impact, row.action, row.recovered]) assert.ok(ja.has(key), key);
  }
  assert.equal(groups.size, 6);
  assert.equal(rows.find(row => row.id === 'link').code, 'HY-LINK-01');
  assert.equal(new Set(rows.map(row => row.code)).size, rows.length);
});

function* sources(dir) {
  for (const entry of readdirSync(dir, {withFileTypes: true})) {
    const file = join(dir, entry.name);
    if (entry.isDirectory()) yield* sources(file);
    else if (/\.(?:h|hpp|cpp|mm|inl|inc)$/.test(file)) yield file;
  }
}

test('no unregistered or duplicated diagnostic code in screen text', () => {
  const codes = new Set(rows.map(row => row.code));
  const seen = new Set();
  for (const file of sources(src)) {
    for (const [code] of readFileSync(file, 'utf8').matchAll(/\bHY-[\w-]*/gi)) {
      assert.ok(codes.has(code), file + ' ' + code);
      assert.ok(!seen.has(code), 'duplicate ' + code);
      seen.add(code);
      assert.equal(file, join(src, 'HyphaFaultCodes.h'));
    }
  }
  assert.deepEqual(seen, codes);
});

test('fault exclusions', () => {
  const triggers = [...read('HyphaFaultTriggers.h').matchAll(/^    \{ Id::(\w+), "([^"]+)"(?:, Operation::\w+)? \},$/gm)];
  assert.ok(triggers.length >= 140);
  assert.equal(triggers.length, read('HyphaFaultTriggers.h').match(/^    \{ Id::/gm).length);
  const unique = new Set();
  for (const [, id, line] of triggers) {
    assert.ok(rows.some(row => row.id === id), id);
    assert.ok(!unique.has(line), line);
    unique.add(line);
    assert.doesNotMatch(line, /^(?:WAITING|PREPARING|NO INPUT|NO SIGNAL|NO AUDIO SOURCE|NOT READY|RETRYING)\b/i);
  }
  assert.match(read('HyphaFaultSources.h'), /showsAppReturnPending \(app\).*Id::none/);
  assert.doesNotMatch(read('HyphaFaultSources.h'), /case Reason::(?:noSignal|closed|permission|protectedAudio|noEligibleAppListed)/);
});

test('fault text matrix', () => {
  // Conservative advance model in logical pixels. Native shaping is tested in kirin_fault_matrix.
  for (const width of [300, 375, 450, 600, 900]) {
    for (const row of rows) for (const japanese of [false, true]) {
      const tr = s => japanese ? ja.get(s) : s;
      const body = width <= 450 ? 14 : width === 600 ? 16 : 20;
      const available = width - 48;
      const advance = (text, size) => Array.from(text).reduce((n, c) =>
        n + size * (c.charCodeAt(0) > 127 || /[MW]/.test(c) ? 1 : 0.72), 0);
      let height = Math.max(25, Math.ceil((body - 2) * 1.25));
      for (const line of [tr(row.event) + (japanese ? '' : ' ') + tr(row.impact), tr(row.action)]) {
        let count = 1, used = 0;
        for (const part of japanese ? Array.from(line) : line.split(/(?<= )/)) {
          const size = advance(part, body);
          assert.ok(size <= available, part);
          if (used + size > available) { count++; used = 0; }
          used += size;
        }
        assert.ok(count <= 6);
        height += Math.ceil(body * 1.25) * count + 1;
      }
      assert.ok(advance(tr('Code %1').replace('%1', row.code), body - 2) + 68 < available, row.code);
      const actionWidth = /^(?:appStart|appTimeout|appExit|appAudio|allStop|attach)$/.test(row.id) ? 64
        : (/^HY-REF-|^HY-LINK-01$/.test(row.code) && width >= 375 ? (width >= 450 ? 206 : 88) : 0);
      const label = tr('Code %1').replace('%1', row.code);
      assert.ok(advance(label, body - 2) + 68 + actionWidth <= width - 12, row.code + ' buttons ' + width);
      assert.ok(height + 4 < width * 2 / 3, row.code);
    }
  }
});

test('both trouble tables match the catalog cell by cell', () => {
  for (const japanese of [false, true]) {
    const doc = readFileSync(join(root, 'docs/manual', japanese ? 'trouble.ja.md' : 'trouble.md'), 'utf8');
    const tr = key => japanese ? ja.get(key) : key;
    const expected = rows.map(row => [row.code, tr(row.event) + (japanese ? '' : ' ') + tr(row.impact),
      tr(row.action), tr(row.recovered)]);
    const body = doc.split('<!-- hypha-faults -->')[1].split('<!-- /hypha-faults -->')[0].trim();
    const actual = body.split('\n').slice(2).map(line => line.split('|').slice(1,-1).map(s => s.trim()));
    assert.deepEqual(actual, expected);
    assert.equal(doc.match(/OS-LINK-01/g)?.length, 1);
    assert.ok(actual.find(([code]) => code === 'HY-LINK-01')[3].includes('OS-LINK-01'));
    assert.equal(doc.match(/HY-[A-Z]+-\d+/g)?.length, rows.length);
    assert.deepEqual(doc.match(/\bHY-[\w-]*/gi), rows.map(row => row.code));
    const support = japanese ? 'お問い合わせ' : 'contact support';
    assert.ok(doc.indexOf(support) > doc.indexOf('<!-- /hypha-faults -->'));
    assert.equal(doc.match(japanese ? /お問い合わせ/g : /contact support/gi)?.length, 1);
  }
});

test('every recognised sentence is one the product can still say, in both languages', () => {
  const triggers = read('HyphaFaultTriggers.h');
  const lines = new Map([...triggers.matchAll(/^    \{ Id::(\w+), "([^"]+)"(?:, Operation::\w+)? \},$/gm)]
    .map(([, id, key]) => [key, id]));
  for (const [line, id] of [
    ['Backup unavailable. Reopen Hypha to retry', 'backup'], ['Meter engine not ready. Reload Hypha', 'capture'],
    ['Capture failed. Try again.', 'capture'], ['Export failed. Try saving again.', 'prepare'],
    ['Reset failed. Retry Reset Meter Session', 'reset'], ['TP / Clip not cleared. Retry CLEAR', 'clear'],
    ['Could not read the saved Hypha settings. Reopen a copy saved with a compatible version.', 'project'],
    ['Update check not sent. Try again later', 'update'], ['Browser not opened. Check default browser', 'browser'],
  ]) assert.equal(lines.get(line), id, line);
  assert.equal(lines.get("THE FILE'S REAL LENGTH DIFFERS"), 'recordMismatch');
  assert.match(read('HyphaReferenceFault.h'), /CueSubstitute::lengthDiffers\)\s*return Id::recordMismatch;/);
});

test('fault test registration reaches the recovery cases', () => {
  const cmake = read('../CMakeLists.txt');
  const cases = cmake.match(/foreach\(case IN ITEMS ([^\n)]+)\)\s*add_test\(NAME kirin_fault_\$\{case\} COMMAND KirinUiRenderContractTests --fault-\$\{case\}\)/);
  assert.ok(cases);
  const names = cases[1].split(/\s+/);
  assert.deepEqual(names, ['save', 'helper', 'audio', 'version', 'matrix']);
  const main = read('../tests/ui_render_contract_test.cpp');
  assert.match(main, /#include "Jobs14MeasureRenderArgv.h"/);
  assert.match(main, /#include "EarlyUiRenderDispatch.h"/);
  assert.match(read('../tests/EarlyUiRenderDispatch.h'), /jobs14MeasureRenderArgv \(argc, argv\)/);
  const dispatch = read('../tests/Jobs14MeasureRenderArgv.h');
  assert.match(dispatch, /#include "FaultNoticeContract.h"/);
  assert.match(dispatch, /option.substr \(0, 8\) == "--fault-"\) return fault_cases::run \(option\);/);
  const tests = read('../tests/FaultNoticeContract.h');
  assert.deepEqual([...tests.matchAll(/option == "--fault-(\w+)"/g)].map(m => m[1]), names);
  for (const call of ['save()', 'helper (false)', 'helper (true)', 'version()', 'inputs()'])
    assert.ok(tests.includes(call + ';'), call);
});

test('stopped format transition reaches PRE version rejection and recovery', () => {
  const clock = read('../cmake/ProductTestClock.cmake');
  const entry = clock.match(/add_test\(NAME kirin_stopped_format_transition COMMAND KirinProcessorWallClockTests (--[\w-]+)\)/);
  assert.ok(entry, 'missing stopped format test registration');
  const main = read('../tests/processor_wall_clock_test.cpp');
  const branch = main.split('if (mode == "' + entry[1] + '")')[1];
  assert.ok(branch, entry[1]);
  assert.match(branch.split('return 0;')[0], /verifyStoppedMeasurementScope\s*\(\);/);
  const scope = read('../tests/StoppedMeasurementScope.h');
  const body = scope.split('void verifyStoppedMeasurementScope()')[1].split('\n}')[0];
  assert.match(body, /verifyStoppedBuildMismatchNotice\s*\(passivePost\);/);
  const recovery = read('../tests/StoppedBuildMismatchNoticeCases.h').replace(/\s+/g, '');
  let offset = 0;
  for (const step of ['require(!api->registerEndpoint(&old),', '"PAIR_BUILD_MISMATCH"',
    'require(issue==Id::build,', 'words.code.contains(hypha::fault::find(Id::build)->code)',
    'pToken=api->registerEndpoint(&p);require(pToken!=0,', 'api->preparePair(zToken,&request);',
    'require(notices.current(2.)==Id::none,']) {
    const index = recovery.indexOf(step, offset);
    assert.ok(index >= 0, 'missing or out of order: ' + step);
    offset = index + step.length;
  }
});

test('diagnostic copy and save use only the selected code', () => {
  const menu = read('PluginEditorMenu.cpp').split('void KirinHyphaEditor::showFeedbackInformationMenu()')[1]
    .split('void KirinHyphaEditor::')[0];
  assert.match(menu, /if \(selected == 602\) juce::SystemClipboard::copyTextToClipboard \(item->code\);/);
  assert.match(menu, /if \(selected == 603\) safe->saveDiagnosticCode \(id\);/);
  const save = read('PluginEditorFeedback.cpp').split('void KirinHyphaEditor::saveDiagnosticCode')[1]
    .split('juce::String KirinHyphaEditor::faultAction')[0];
  assert.match(save, /writeText \(stage, hypha::fault::find \(id\)->code\)/);
  assert.match(save, /installWithoutReplace \(stage, path\)/);
  assert.match(save, /path.exists\(\) \|\| path.isSymbolicLink\(\)/);
  assert.doesNotMatch(menu + save, /getFullPathName|trackName|sourceLabel|songTitle/);
});

test('a successful write only clears the matching operation', () => {
  const notices = read('HyphaFaultNotice.h');
  assert.match(notices, /action.pending \| issue.bit\(\)/);
  assert.match(notices, /action.pending &= ~issue.bit\(\);/);
  assert.match(notices, /if \(action.pending == 0\) action = \{\};/);
  const feedback = read('PluginEditorFeedback.cpp');
  assert.match(feedback, /Capture saved"\) notices.resolved \(\{ Id::write, hypha::fault::Operation::image \}\)/);
  for (const method of ['report', 'resolved'])
    assert.ok(feedback.includes('faults.' + method + ' ({ hypha::fault::Id::write, hypha::fault::Operation::diagnostic }'));
  assert.match(read('PluginEditorLiveBlind.cpp'), /resolved \(\{ hypha::fault::Id::write, hypha::fault::Operation::blind \}\)/);
  assert.match(read('PluginEditorLanguage.cpp'), /resolved \(hypha::fault::trigger \(failure\)\)/);
});

test('hidden editors pause the fault clock until the next presentation', () => {
  assert.match(read('PluginEditorLifecycle.cpp'), /if \(! showing\) feedbackStrip.faults.current \(nowSecs\(\), false\)/);
  assert.match(read('PluginEditor.cpp'), /faults.current \(now, ! suppress && isVisible\(\) && \(getPeer\(\) == nullptr \|\| isShowing\(\)\)\)/);
  assert.match(read('../tests/FaultNoticeContract.h'), /static_assert \(checks::saveTiming\(\)\)/);
});

test('registered faults check timing and painted Japanese glyphs', () => {
  const contract = read('../tests/FaultNoticeContract.h');
  for (const check of ['saveTiming', 'helperTimeout', 'captureFailure', 'versionRecovery', 'catalogTiming'])
    assert.ok(contract.includes('static_assert (checks::' + check + '());'), check);
  assert.match(contract, /log\.enableNativeMetrics\(\);/);
  assert.match(contract, /row.area.getIntersection \(row.clip\)/);
  assert.match(contract, /row.required <= room.getWidth\(\) && row.sentWidth <= room.getWidth\(\)/);
  assert.match(contract, /room.getHeight\(\) \+ 0\.01f >= row.height/);
  const wall = read('../tests/StoppedBuildMismatchNoticeCases.h');
  assert.equal(wall.match(/notices.observeMeasurement \(/g)?.length, 2);
  assert.match(wall, /2\., pToken != 0/);
  const cmake = read('../CMakeLists.txt');
  assert.ok(cmake.indexOf('include(cmake/NativeStorageGuard.cmake)') > cmake.indexOf('add_test(NAME kirin_fault_'));
});

test('partial set reads, lost target files and start failures are told apart', () => {
  assert.match(read('HyphaFaultTriggers.h'), /Id::library, "Some Kirin OS sets were not read\./);
  assert.match(read('HyphaReferenceFault.h'), /view\.songSets\.empty\(\) \? Id::schema : Id::library/);
  assert.match(read('PluginEditorReferenceRoles.cpp'), /faults\.resolved \(hypha::fault::Id::library\)/);
  const service = read('reference_audition/ReferenceTargetService.h');
  assert.equal(service.match(/setIssue \("MEASUREMENT DID NOT START"\)/g)?.length, 2);
  assert.match(service, /Check::changed \? fileChanged : fileUnconfirmed/);
  assert.equal(ja.get('Reopen the DAW or reinstall Hypha.'), 'DAWを開き直すか、Hyphaを再インストール。');
  assert.equal(ja.get('Source rejected.'), '音源は拒否されました。');
});

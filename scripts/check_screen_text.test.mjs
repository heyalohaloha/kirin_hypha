import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

import { catalogEnglish, findPlaceholderMismatches, findStale, findUnreachablePatterns, findUntranslated, literals, looksLikeProse }
  from './check_screen_text.mjs';

// A small tree shaped like the repository: one catalog section, one screen source, one Rust
// source and the kept list.
function fixture({ catalog, screen, rust = '', kept = '' }) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-screen-text-'));
  const source = path.join(root, 'juce_shell', 'src');
  fs.mkdirSync(source, { recursive: true });
  fs.mkdirSync(path.join(root, 'scripts'));
  fs.mkdirSync(path.join(root, 'crates', 'kirin_measure', 'src'), { recursive: true });
  fs.writeFileSync(path.join(source, 'HyphaJapaneseFixture.cpp'),
    `const Entry entries[] = {\n${catalog}\n};\n`);
  fs.writeFileSync(path.join(source, 'Screen.cpp'), screen);
  fs.writeFileSync(path.join(root, 'crates', 'kirin_measure', 'src', 'lib.rs'), rust);
  fs.writeFileSync(path.join(root, 'scripts', 'screen_text_kept.tsv'), `# kept\n${kept}`);
  return root;
}

function withFixture(parts, check) {
  const root = fixture(parts);
  try { check(root); } finally { fs.rmSync(root, { recursive: true, force: true }); }
}

test('literals join adjacent pieces and read byte escapes as UTF-8', () => {
  const found = literals('auto a = "Choose a " "range"; // "comment"\nauto b = "\\xCE\\x94 up";\n');
  assert.deepEqual(found.map(literal => literal.text), ['Choose a range', 'Δ up']);
});

test('sentences and long capital statuses are prose; labels are not', () => {
  assert.equal(looksLikeProse('Choose history time range'), true);
  assert.equal(looksLikeProse('PRE REQUIRED FOR DELTA'), true);
  assert.equal(looksLikeProse('MAX TP'), false);
  assert.equal(looksLikeProse('LUFS'), false);
  assert.equal(looksLikeProse('ヘルプ help text'), false);
});

test('catalog entries, patterns, composed pieces and joined facts count as translated', () => {
  withFixture({
    catalog: [
      '{ "Choose history time range", u8"履歴" },',
      '{ "WARMING %1 S", u8"準備中 %1 S" },',
      '{ "Open Kirin OS.\\nSaved presets arrive.", u8"開く" },',
      '{ "BLIND STOPPED", u8"中止" },',
      '{ "RETURN A EXPLICITLY", u8"戻す" },',
    ].join('\n'),
    screen: [
      'a.setTooltip ("Choose history time range");',
      'b = "WARMING " + n + " S";',
      'c = "Open Kirin OS.\\n" "Saved presets arrive.";',
      'd = "BLIND STOPPED / RETURN A EXPLICITLY";',
    ].join('\n'),
  }, root => assert.deepEqual(findUntranslated(root), []));
});

test('new prose without Japanese is found, and a kept reason clears it', () => {
  const parts = {
    catalog: '{ "Choose history time range", u8"履歴" },',
    screen: 'a.setTooltip ("Choose a new range");\nb = "NEW STATUS IS HERE";\n',
  };
  withFixture(parts, root => assert.deepEqual(
    findUntranslated(root).map(finding => finding.text), ['Choose a new range', 'NEW STATUS IS HERE']));
  withFixture({ ...parts, kept: 'Choose a new range\tlegend\nNEW STATUS IS HERE\tlabel\n' },
    root => assert.deepEqual(findUntranslated(root), []));
});

test('a kept line needs its reason', () => {
  withFixture({ catalog: '', screen: '', kept: 'Choose a new range\n' },
    root => assert.throws(() => findUntranslated(root), /no reason/));
});

test('entries whose English left the source are stale; composed and engine English is present', () => {
  withFixture({
    catalog: [
      '{ "PAIR SELECT PRE", u8"選択" },',
      '{ "Failed to start record", u8"失敗" },',
      '{ "Pair list: %1 ready POSTs", u8"準備 %1" },',
      '{ "Gone from the source", u8"消えた" },',
    ].join('\n'),
    screen: 'a = "PAIR " + name;\nb = "SELECT PRE";\nc = "Pair list: " + n + " ready POST";\n',
    rust: 'let message = "Failed to start record";\n',
    kept: 'Kept but removed\tlegend\n',
  }, root => {
    assert.equal(catalogEnglish(root).english.length, 4);
    assert.deepEqual(findStale(root).map(entry => `${entry.kind}:${entry.english}`),
      ['catalog:Gone from the source', 'kept:Kept but removed']);
  });
});

test('the A/B tail notice that can reach the screen has Japanese', () => {
  const root = fileURLToPath(new URL('..', import.meta.url));
  const catalog = catalogEnglish(root);
  assert.ok(catalog.exact.has('Offline export: A/B return is still pending'));
  assert.ok(catalog.exact.has('Put PRE before processing and POST after it.'));
  assert.ok(catalog.exact.has('Choose the PRE on that track below.'));
});

test('only explicitly included catalog entries can cover a screen sentence', () => {
  withFixture({ catalog: '', screen: 'a = "Choose a preamp setting"; b = "Choose a monitor setting";' }, root => {
    const dir = path.join(root,'juce_shell','src');
    fs.appendFileSync(path.join(dir,'HyphaJapaneseFixture.cpp'), '\n#include "HyphaJapaneseFixtureEntries.h"\n');
    fs.writeFileSync(path.join(dir,'HyphaJapaneseFixtureEntries.h'), '{ "Choose a preamp setting", u8"設定を選択" },\n');
    fs.writeFileSync(path.join(dir,'HyphaJapaneseUnusedEntries.h'), '{ "Choose a monitor setting", u8"設定を選択" },\n');
    assert.deepEqual(findUntranslated(root).map(x => x.text), ['Choose a monitor setting']);
  });
});

test('native picker resource covers only explicit native localization calls, not a plug-in label', () => {
  withFixture({ catalog: '', screen: 'a = "Please reopen the picker";' }, root => {
    const dir = path.join(root,'juce_shell','tools','app_compare_mac');
    fs.mkdirSync(path.join(dir,'ja.lproj'),{recursive:true});
    fs.writeFileSync(path.join(dir,'ja.lproj','Localizable.strings'), '"Please reopen the picker" = "選択画面を開き直してください";\n');
    fs.writeFileSync(path.join(dir,'Fixture.mm'), 'a = NSLocalizedString(@"Please reopen the picker",nil);\nb = @"Please reopen the picker";\n');
    const findings = findUntranslated(root).filter(x => x.text === 'Please reopen the picker');
    assert.equal(findings.length,2);
  });
});

test('split SIGNAL prose requires each Japanese key and known locale branch', () => {
  const english = 'Partial result: no quiet reference';
  for (const [catalogPresent, branchPresent] of [[true,true],[true,false],[false,true],[false,false]]) {
    const root = fixture({ catalog:catalogPresent ? '{ "PARTIAL NO QUIET REFERENCE", u8"一部欠測" }' : '', screen:'' });
    try {
      const measure = path.join(root,'juce_shell/src/measure');
      fs.mkdirSync(measure);
      fs.writeFileSync(path.join(measure,'SignalTerminalStatus.h'), 'if (key == "PARTIAL NO QUIET REFERENCE") return "'+english+'";');
      if (branchPresent) fs.writeFileSync(path.join(measure,'SignalPlanPainter.cpp'),
          'const auto terminalText = japanese ? terminalReason : signalTerminalEnglishText (terminalReason);\n'
          +'auto shown = i18n::tr (juce::String::fromUTF8 (terminalText.data(), static_cast<int> (terminalText.size())));');
      assert.equal(findUntranslated(root).some(x=>x.text===english), !(catalogPresent && branchPresent));
    } finally {fs.rmSync(root,{recursive:true,force:true});}
  }
});
test('the scoped REAPER discriminator cannot excuse a displayed raw status', () => {
  const root = fixture({catalog:'',screen:''});
  try {
    const measure=path.join(root,'juce_shell/src/measure');fs.mkdirSync(measure);
    fs.writeFileSync(path.join(measure,'MeasureLayout.h'),
      'if (code == "BLOCKED REAPER FAMILY") return "";\nshowToast ("BLOCKED REAPER FAMILY");');
    assert.equal(findUntranslated(root).filter(x=>x.text==='BLOCKED REAPER FAMILY').length,1);
  } finally {fs.rmSync(root,{recursive:true,force:true});}
});

test('N1068 direct, composed and unchanged destination labels are distinct', () => {
    const read = f => fs.readFileSync(new URL('../juce_shell/src/'+f,import.meta.url),'utf8');
    const blind=read('HyphaJapaneseBlind.cpp');
    assert.match(blind,/\{ "Lowered %1 dB to avoid clipping", u8"[^"]*%1 dB[^"]*" \}/);
    for (const f of ['HyphaBlindResultImage.h','HyphaBlindResultSharedCapture.h'])
        assert.match(read(f),/i18n::tr \("Lowered " \+ (?:hypha::)?display_number::fixedAscii \(facts.loweredDb, 1\) \+ " dB to avoid clipping"\)/);
    assert.match(read('HyphaJapaneseDrumSnapshot.cpp'),/u8"PAUSED \/ ESC CLOSE \/ END: LIVE"/);
});

test('logged SIGNAL label and process activity reason exempt only their concrete sink', () => {
  withFixture({catalog: '', screen: ''}, root => {
    const signal = path.join(root,'juce_shell/src/signal');
    const helper = path.join(root,'juce_shell/tools/app_compare_mac');
    fs.mkdirSync(signal,{recursive:true});
    fs.mkdirSync(helper,{recursive:true});
    const diag = path.join(signal,'ProductAdmissionDiag.cpp');
    const activity = path.join(helper,'HelperProductAppReceiver.h');
    fs.writeFileSync(diag,'row << \"\\tSIGNAL_WAIT\\tside=\";');
    fs.writeFileSync(activity,'[process beginActivityWithOptions:flags reason:@"Hypha APP comparison"];');
    fs.writeFileSync(path.join(helper,'HelperCaptureQueueTest.cpp'),'fail ("fixture test message only");');
    assert.deepEqual(findUntranslated(root),[]);
    fs.appendFileSync(diag,'\nlabel.setText ("SIGNAL WAIT side");');
    fs.appendFileSync(activity,'\nlabel.setText ("Hypha APP comparison");');
    fs.writeFileSync(path.join(helper,'ProductPicker.cpp'),'label.setText ("fixture test message only");');
    assert.deepEqual(findUntranslated(root).map(f=>f.text).sort(),
      ['Hypha APP comparison','SIGNAL WAIT side','fixture test message only'].sort());
  });
});

test('a value is in both languages or in neither', () => {
  withFixture({
    catalog: [
      '{ "%1: press %2 again.", u8"%2を押し直す" },',
      '{ "Matched %1 dB",\n  // a comment inside the entry\n  u8"合わせた %1 dB" },',
      '{ "Press again.", u8"%1を押し直す" },',
    ].join('\n'),
    screen: '',
  }, root => assert.deepEqual(findPlaceholderMismatches(root).map(pair => pair.english),
    ['%1: press %2 again.', 'Press again.']));
});

test('the catalog of this repository carries the same values in both languages', () => {
  assert.deepEqual(findPlaceholderMismatches(fileURLToPath(new URL('..', import.meta.url))), []);
});

test('an entry whose own English an earlier one takes is found', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'catalog-order-'));
  try {
    const src = path.join(root, 'juce_shell', 'src');
    fs.mkdirSync(src, { recursive: true });
    const write = (name, text) => fs.writeFileSync(path.join(src, name), text);
    write('HyphaJapaneseCatalog.h', 'inline auto sections() { return { firstSection(), secondSection() }; }');
    // Read by name, the file of the second section comes first: the order is the one of sections().
    write('HyphaJapaneseA.cpp', '{ "Play the DAW and the app, then press %1", u8"両方を再生し %1" },\n{ "%1 / %2 s", u8"%1・%2 秒" },\nSection secondSection() noexcept');
    write('HyphaJapaneseB.cpp', '{ "Play the DAW and %1", u8"DAW と %1 を再生" },\nSection firstSection() noexcept');
    assert.deepEqual(findUnreachablePatterns(root).map(pair => [pair.english, pair.taker]),
      [['Play the DAW and the app, then press %1', 'Play the DAW and %1']]);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('a pattern taken by one that swaps the arguments is found', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-screen-order-'));
  const source = path.join(root, 'juce_shell', 'src');
  fs.mkdirSync(source, { recursive: true });
  try {
    fs.writeFileSync(path.join(source, 'HyphaJapaneseCatalog.h'), 'return { firstSection() };\n');
    fs.writeFileSync(path.join(source, 'HyphaJapaneseA.cpp'),
      '{ "%1 of %2", u8"%1 / %2" },\n{ "%2 of %1", u8"%1 / %2" },\nSection firstSection() noexcept');
    assert.deepEqual(findUnreachablePatterns(root).map(pair => [pair.english, pair.taker]), [['%2 of %1', '%1 of %2']]);
  } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('every pattern of this repository is reached by its own English', () => {
  assert.deepEqual(findUnreachablePatterns(fileURLToPath(new URL('..', import.meta.url))), []);
});

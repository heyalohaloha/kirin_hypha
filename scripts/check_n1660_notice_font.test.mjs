import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdirSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { findUntranslated } from './check_screen_text.mjs';

const r = file => readFileSync(new URL('../' + file, import.meta.url), 'utf8');
test('status outcomes are readable copy, without changing their source IDs', () => {
  const catalog = r('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
  assert.match(catalog, /"BLOCKED OTHER MEASUREMENT", u8"別の測定の終了まで待機"/);
  assert.match(catalog, /"BLOCKED STOPPED HOST NOT LISTED", u8"このDAWと形式は停止中測定に未対応"/);
  assert.doesNotMatch(catalog, /"Results: gaps"/);
  assert.doesNotMatch(r('juce_shell/src/HyphaJapaneseObservatory.cpp'), /"Check the DAW audio engine"/);
});

test('status fitting and the actual draw share the selected face; song names remain separate', () => {
  const type = r('juce_shell/src/HyphaTypography.cpp');
  const lu = r('juce_shell/src/HyphaLuFacePainter.cpp');
  const metric = r('juce_shell/src/HyphaMetricInstrumentCandidate.h');
  assert.match(type, /"Hiragino Sans", "W3"[^;]+withExtraKerningFactor \(-0.03f\)/);
  assert.match(type, /ivoryNoticeFontLike[\s\S]{0,190}makeReadableHiraginoFont/);
  assert.match(type, /ivorySongFontLike[\s\S]{0,300}"W6"/);
  for (const face of [lu, metric]) {
    assert.match(face, /songNameFont \(font, text\) : [^:;]+::noticeFont \(font, text\)/);
    assert.match(face, /ellipsizedKeepingVersion \(text, textFont[^;]+;[\s\S]{0,95}drawMeasured \(g, shown, [^,]+, textFont,/);
  }
});

test('non-UI stderr exemption is confined to the one file, literal and sink', () => {
  const folder = mkdtempSync(path.join(tmpdir(), 'hn-screen-text-sink-'));
  mkdirSync(path.join(folder, 'juce_shell/src/app_compare'), {recursive:true});
  mkdirSync(path.join(folder, 'scripts'), {recursive:true});
  writeFileSync(path.join(folder, 'scripts/screen_text_kept.tsv'), '');
  const key = '"Hypha APP qos=%d parent snd/rcv=%d/%d child snd/rcv=%d/%d bytes\\n"';
  const source = 'juce_shell/src/app_compare/PostHelperMacLaunch.cpp';
  const other = 'juce_shell/src/app_compare/OrdinaryEditor.cpp';
  const cases = [
    [source, 'std::fprintf(stderr, ' + key + ', 0);', 0],
    [source, 'display(' + key + ');', 1],
    [source, 'std::fprintf(stdout, ' + key + ', 0);', 1],
    [other,  'std::fprintf(stderr, ' + key + ', 0);', 1],
  ];
  for (const [file, contents, expected] of cases) {
    writeFileSync(path.join(folder, source), '');
    writeFileSync(path.join(folder, other), '');
    writeFileSync(path.join(folder, file), contents);
    assert.equal(findUntranslated(folder).length, expected, file + ': ' + contents);
  }
});

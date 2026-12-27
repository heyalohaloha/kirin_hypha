import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';

import { findTypographyViolations, scanTypographySources } from './check_typography_source.mjs';

test('typed multiline font calls and non-compressing labels pass', () => {
  const source = `
    g.setFont (monoFont (
        presentation, typography::TextRole::axis,
        typography::Composition::visualization));
    label.setMinimumHorizontalScale (1.0f);
  `;
  assert.deepEqual(findTypographyViolations(source), []);
});

test('minimum size and exact glyph use the contracted font factories', () => {
  assert.deepEqual(findTypographyViolations(`
    g.setFont (minimumLabelFont (context, typography::TextRole::axis, typography::Composition::visualization));
    g.setFont (minimumLabelFont (monoFont (context, typography::TextRole::axis, typography::Composition::visualization), 12.0f));
    g.setFont (symbolFontLike (numberFont, boundCodepoint));
  `), []);
  assert.match(findTypographyViolations('g.setFont (minimumLabelFont (context));')[0]?.reason ?? '', /requires presentation context/);
});

test('comments and strings do not create false positives', () => {
  const source = `
    // monoFont (8.0f)
    const char* note = "juce::Font (12.0f) drawFittedText (x)";
    /* font.withHorizontalScale (0.5f); */
  `;
  assert.deepEqual(findTypographyViolations(source), []);
});

test('C++ numeric separators do not hide later typography violations', () => {
  const source = `
    const auto frequency = 1'000.0f;
    g.drawFittedText (text, area, centred, 1, 0.7f);
  `;
  assert.match(findTypographyViolations(source)[0]?.reason ?? '', /drawFittedText/);
});

test('rectangle height changes are not mistaken for font mutations', () => {
  const source = `
    const auto band = inner.withY (42.0f).withHeight (inner.getHeight() * 0.12f);
    plot.setHeight (availableHeight);
  `;
  assert.deepEqual(findTypographyViolations(source), []);
});

test('semantic font results remain protected even when the variable is not named font', () => {
  const source = `
    auto metric = monoFont (presentation, typography::TextRole::axis);
    metric.setHeight (9.0f);
  `;
  assert.match(findTypographyViolations(source)[0]?.reason ?? '', /height mutation/);
});

for (const [name, source, reason] of [
  ['legacy numeric font', 'g.setFont (monoFont (8.0f));', /requires presentation context/],
  ['legacy variable font', 'g.setFont (labelFont (height));', /requires presentation context/],
  ['direct font', 'auto font = juce::Font ("Arial", 12.0f, 0);', /direct juce::Font/],
  ['font options', 'auto options = juce::FontOptions { 12.0f };', /FontOptions/],
  ['height mutation', 'auto smaller = font.withHeight (9.0f);', /height mutation/],
  ['horizontal scale', 'auto narrow = font.withHorizontalScale (0.7f);', /compression/],
  ['fitted text', 'g.drawFittedText (text, area, centred, 1, 0.7f);', /drawFittedText/],
  ['label compression', 'label.setMinimumHorizontalScale (0.72f);', /must remain 1.0/],
  ['untyped setFont', 'g.setFont (someFont);', /must consume a semantic typography factory/],
]) test(`${name} fails`, () => {
  assert.match(findTypographyViolations(source)[0]?.reason ?? '', reason);
});

test('screen text is drawn only through the text_style boundary (INV-S40)', () => {
  const direct = 'g.drawText ("WAITING", area, centred, false);';
  assert.match(findTypographyViolations(direct, 'juce_shell/src/NewPainter.cpp')[0]?.reason ?? '',
    /drawn through text_style/);
  assert.match(findTypographyViolations('g.drawMultiLineText (text, 0, 10, 80);',
    'juce_shell/src/NewPainter.cpp')[0]?.reason ?? '', /drawn through text_style/);
  assert.deepEqual(findTypographyViolations(direct, 'juce_shell/src/HyphaTextStyle.cpp'), []);
  assert.deepEqual(findTypographyViolations(direct, 'juce_shell/tests/Baseline.cpp'), []);
  assert.deepEqual(findTypographyViolations(
    'text_style::drawText (g, "WAITING", area, centred);', 'juce_shell/src/NewPainter.cpp'), []);
});

test('text outside ASCII says its encoding', () => {
  for (const source of [
    'auto a = juce::String (juce::CharPointer_UTF8 ("PRE — POST"));',
    'auto b = juce::String::fromUTF8 (\n    "待機中");',
    'const Entry e { "WAITING", u8"待機中" };',
    'auto c = u"document-α";',
    'auto d = juce::CharPointer_UTF8 ("A "\n    "— B");',
  ]) assert.deepEqual(findTypographyViolations(source), [], source);
  assert.match(findTypographyViolations('return "PRE IS OFF — ENABLE PRE";')[0]?.reason ?? '',
    /outside ASCII/);
  assert.match(findTypographyViolations('auto e = juce::String (" · ABSOLUTE");')[0]?.reason ?? '',
    /outside ASCII/);
});

test('the native twin of a contracted font is a typography factory', () => {
  assert.deepEqual(findTypographyViolations(
    'g.setFont (nativeTextFontLike (monoFont (context, typography::TextRole::status)));'), []);
  assert.match(findTypographyViolations('g.setFont (nativeTextFontLike ());')[0]?.reason ?? '',
    /requires presentation context/);
});

test('the colour observer only forwards an unchanged font; other font selection stays checked', () => {
  const observer = 'juce_shell/tests/AttackPaintColourLog.h';
  const forward = 'void setFont (const juce::Font& f) override { native->setFont (f); }';
  assert.deepEqual(findTypographyViolations(forward, observer), []);
  assert.match(findTypographyViolations(forward, 'juce_shell/src/Other.cpp')[0]?.reason ?? '', /semantic typography/);
  assert.match(findTypographyViolations(forward, 'juce_shell/tests/Other.h')[0]?.reason ?? '', /semantic typography/);
  assert.match(findTypographyViolations(forward.replace('setFont (f)', 'setFont (otherFont)'), observer)[0]?.reason ?? '', /semantic typography/);
  assert.match(findTypographyViolations(`${forward}\ng.setFont (otherFont);`, observer)[0]?.reason ?? '', /semantic typography/);
  assert.match(findTypographyViolations(`${forward}\nauto font = juce::Font (12.0f);`, observer)[0]?.reason ?? '', /direct juce::Font/);
});

test('untracked source files are included by the filesystem walk', () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-typography-source-'));
  try {
    const directory = path.join(root, 'juce_shell', 'src');
    fs.mkdirSync(directory, { recursive: true });
    fs.writeFileSync(path.join(directory, 'NewSurface.cpp'), 'auto font = labelFont (size);\n');
    assert.deepEqual(scanTypographySources(root).map(finding => finding.path),
      ['juce_shell/src/NewSurface.cpp']);
  } finally {
    fs.rmSync(root, { recursive: true, force: true });
  }
});

import {readFileSync} from "node:fs";


test("live language switch recomputes a pending feedback key and its accessibility text", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditorLanguage.cpp",import.meta.url),"utf8"); for (const s of ["appliedLanguageRevision = hypha::i18n::revision()", "observatoryView.refreshFeedbackLanguage();", "layOut (*this);"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaObservatoryViewState.cpp",import.meta.url),"utf8"); for (const s of ["const auto visibleText = i18n::tr (feedbackText);", "setDescription (visibleText);", "statusButton.setTooltip (visibleText);"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditorOperations.cpp",import.meta.url),"utf8"); for (const s of ["showActionRefusal (\"SIGNAL plan changed. Reopen the menu for the current plan.\")"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditorFeedback.cpp",import.meta.url),"utf8"); for (const s of ["toastText = msg"]) assert.ok(x.includes(s), s); }
});


test("N1048 numeric placeholders and rounded zero stay render-only", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/HyphaDisplayNumber.h",import.meta.url),"utf8"); for (const s of ["Display only", "withMinus (text)"]) assert.ok(x.includes(s), s); }
});


test("N1050 updated observatory keeps existing text, surface and LED vocabulary", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/HyphaObservatoryView.cpp",import.meta.url),"utf8"); for (const s of ["surface_material::paintPanel", "COL_LED_BLUE", "paintFooter"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/HyphaObservatoryViewFooter.cpp",import.meta.url),"utf8"); for (const s of ["text_style::shownWidth", "surface_material::paintPanel"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/HyphaObservatoryViewLayout.cpp",import.meta.url),"utf8"); for (const s of ["getLocalBounds()"]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(fs.readFileSync(new URL("../juce_shell/src/HyphaObservatoryView.cpp",import.meta.url),"utf8"), /backdrop-filter/i);
});

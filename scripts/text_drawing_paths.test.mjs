// 画面の字は text_style と共通の LookAndFeel だけが描く。JUCE の描き方を直に使うと、日本語の字形の無い
// 書体のまま描かれ、読めない記号になる（12-25、BLIND の問いの字で起きた）。
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../juce_shell/src');
const direct = /LookAndFeel_V[1-4]::draw(?:Label|ButtonText|ComboBoxText\w*)|\bg\.draw(?:FittedText|SingleLineText|MultiLineText|Text)\s*\(/;
// 日本語の書体を自分で選んでから描く所だけ。数は増やさない。
const allowed = new Map([
  ['HyphaTextLookAndFeel.h', 3],
  ['HyphaTextStyle.cpp', Infinity],
  ['measure/AutoDeltaComparisonCallout.h', 3],
]);
const files = readdirSync(root, { recursive: true }).filter(name => /\.(?:h|cpp|mm)$/.test(name));

test('screen text is drawn only by the shared text style', () => {
  const found = new Map();
  for (const name of files) {
    const lines = readFileSync(path.join(root, name), 'utf8').split('\n')
      .filter(line => direct.test(line.replace(/\/\/.*$/, '')));
    if (lines.length) found.set(name.split(path.sep).join('/'), lines);
  }
  for (const [name, lines] of found)
    assert.ok(lines.length <= (allowed.get(name) ?? 0), `${name}: ${lines.map(line => line.trim()).join(' | ')}`);
});
test('the check finds a label drawn directly', () => {
  assert.match('if (&label == fixedQuestion) juce::LookAndFeel_V4::drawLabel (g, label);', direct);
  assert.match('g.drawFittedText (tr (key), area, just, 2);', direct);
  assert.doesNotMatch('text_style::drawText (g, words, area, just);', direct);
});

// A juce::TextEditor draws its words itself: with the default font Logic shows Japanese as other characters.
const editor = /\bjuce::TextEditor\s+\w+(?:\s*,\s*\w+)*\s*;|\baddTextEditor\s*\(|make_unique<(?:juce::TextEditor|NameTextEditor)>/;
const japaneseFace = /\b(?:setFont|applyFontToAllText)\s*\([^;]*\b(?:nativeTextFont|nativeTextFontLike|displayTextFont)\b/s;
test('every text editor is given a face that has Japanese', () => {
  const digitsOnly = new Set(['HyphaReferenceAWindowControl.h']); // 3-600 seconds
  const sources = files.map(name => name.split(path.sep).join('/'));
  let seen = 0;
  for (const name of sources) {
    const text = readFileSync(path.join(root, name), 'utf8');
    if (!editor.test(text) || digitsOnly.has(name)) continue;
    const partner = name.replace(/\.h$/, '.cpp');
    const all = text + (partner !== name && sources.includes(partner) ? readFileSync(path.join(root, partner), 'utf8') : '');
    ++seen;
    assert.match(all, japaneseFace, `${name}: a TextEditor without nativeTextFont, nativeTextFontLike or displayTextFont`);
  }
  assert.ok(seen >= 5, `only ${seen} text editors found`);
});

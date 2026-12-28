import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync, readdirSync} from 'node:fs';

const src = new URL('../juce_shell/src/', import.meta.url);
const files = readdirSync(src, {recursive: true})
  .filter(name => /\.(cpp|h|inc)$/.test(name))
  .map(name => [name.replaceAll('\\', '/'), readFileSync(new URL(name, src), 'utf8')]);
const code = text => text.replace(/\/\/.*$/gm, '');

// A menu with no look of its own, shown straight from the editor, gets JUCE's face: Japanese is boxes on Windows.
test('every popup menu that is shown was given a Hypha look first', () => {
  let shown = 0;
  const bare = [];
  for (const [name, text] of files) {
    const source = code(text);
    let from = 0;
    for (const call of source.matchAll(/([^\s;{}]*)\s*\.\s*(?:showMenuAsync|showMenu|showAt)\s*\(/g)) {
      shown += 1;
      const receiver = call[1];
      const before = source.slice(from, call.index);
      from = call.index + call[0].length;
      const built = receiver === 'informationMenu()'
        ? /informationMenu\(\)[^;]*\n\{[\s\S]*?setLookAndFeel/.test(source)
        : /^\w+$/.test(receiver) && new RegExp(`\\b${receiver}\\s*\\.\\s*setLookAndFeel \\(`).test(before);
      if (!built) bare.push(`${name}: ${receiver || '(expression)'}`);
    }
  }
  assert.ok(shown >= 24, `shown menus found: ${shown}`);
  assert.deepEqual(bare, []);
});

// The measurement face has Latin letters only. text_style swaps in the Japanese face when the words need it,
// so words may reach the screen only through it.
test('no words are drawn past the Japanese face swap', () => {
  const callout = 'measure/AutoDeltaComparisonCallout.h';
  const allowed = new Set(['HyphaTextStyle.cpp', 'HyphaTypography.cpp', callout]);
  const raw = files.filter(([name, text]) => !allowed.has(name)
      && /\.(?:drawText|drawFittedText|drawMultiLineText|drawSingleLineText|addFittedText|addLineOfText|addCurtailedLineOfText|addJustifiedText)\s*\(/.test(code(text)))
    .map(([name]) => name);
  assert.deepEqual(raw, []);
  const text = files.find(([name]) => name === callout)[1];
  assert.match(text, /static juce::Font axisFont\(\)\s*\{\s*return hypha::nativeTextFontLike/);
  assert.match(text, /g\.setFont \(hypha::labelFont \(axisFont\(\), /);
  assert.doesNotMatch(text, /setFont \([^;]*monoFont|setFont \(\d/);
  const style = files.find(([name]) => name === 'HyphaTextStyle.cpp')[1];
  assert.match(style, /requiresJapaneseGlyphs \(shown\)[\s\S]*nativeTextFontLike/);
});

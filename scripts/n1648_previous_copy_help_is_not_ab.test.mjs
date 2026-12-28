import assert from 'node:assert/strict';
import fs from 'node:fs';
import {test} from 'node:test';
const source = file => fs.readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');
test('old AUTO copy identifies read-only use and receipt status in the same tooltip and spoken description', () => {
  const x = source('HyphaMeasureOpen.h');
  const words = 'Asks Kirin OS to open the previous copy without changing A/B. Readback is not confirmed here.';
  assert.ok(x.includes(words));
  assert.ok(source('HyphaJapaneseMeasureStops.cpp').includes(words));
  assert.match(x, /const auto guidance = mayOpen \? text_style::shownText \(previousCopy \? previousOpenBasis : openBasis\) : juce::String \{\};/);
  assert.match(x, /openButton\.setDescription \(guidance\);\s*openButton\.setTooltip \(guidance\);/);
  assert.match(x, /if \(ticket != request \|\| state != State::opening\) return false;/);
});

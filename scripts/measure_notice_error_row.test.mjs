import fs from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
test('saved MEASURE notice reserves buttons and takes its height from the translated sentences',()=>{
 const s=fs.readFileSync(new URL('../juce_shell/src/HyphaMeasureOpen.h',import.meta.url),'utf8');
 assert.ok(s.includes('text_style::shownWrappedHeight (words, font, inner)') && s.includes('rows.height = y + 4 + 27 + 10;'));
 assert.ok(s.includes('rows.words = sentences();') && s.includes('const auto height = arrange (width).height;') && s.includes('room.withHeight (height)'));
});

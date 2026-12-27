import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const paint=fs.readFileSync(new URL('../src/HyphaReferenceAppEntryPaint.h',import.meta.url),'utf8');
const owner=fs.readFileSync(new URL('../src/HyphaReferenceAppEntry.h',import.meta.url),'utf8');
test('APP status checks actual wrap height down to the same 12px minimum, without changing text',()=>{
 const section=paint.slice(paint.indexOf('const auto message ='),paint.indexOf('// A locally requested DAW return'));
 assert.match(section,/const auto floor = juce::jmin \(12\.f, drawSize\)/);
 assert.match(section,/size = juce::jmax \(floor, size - \.5f\)/);
 assert.match(section,/if \(size <= floor\) break/);
 assert.match(section,/shownWrappedHeight \(text, fitted, area.getWidth\(\)/);
 assert.match(section,/drawLines \(g, text, area, centre/);
 assert.match(owner,/app\.setTooltip \(appDetail\);/);
 assert.match(owner,/auto appDescription = appDetail/);
 assert.match(owner,/app\.setDescription \(appDescription/);
});

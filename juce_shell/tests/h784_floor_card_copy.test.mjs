import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const s=fs.readFileSync(new URL('../src/measure/AutoInventoryCard.inc',import.meta.url),'utf8');
test('long measured-floor reading moves only the qualifier when both unchanged bound and heading fit',()=>{
 const a=s.indexOf('else if (! hasFloorBound && (titled || gridThd || toneThd))');
 const b=s.indexOf('else if (hasFloorBound)',a);
 const section=s.slice(a,b);
 assert.match(section,/const auto floorQualifier/);
 assert.match(section,/測定限界/);
 assert.match(section,/\(limit\)/);
 assert.match(section,/value\.endsWith \(floorQualifier\)/);
 assert.match(section,/shownWidth[^\n]*value[^\n]*r\.getWidth/);
 assert.match(section,/boundFits && headingFits/);
 assert.match(section,/value = bound/);
 assert.match(section,/prefix \+ upper/);
});

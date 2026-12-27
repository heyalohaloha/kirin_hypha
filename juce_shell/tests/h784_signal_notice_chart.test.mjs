import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const src=fs.readFileSync(new URL('../src/measure/SignalPlanPainter.cpp',import.meta.url),'utf8');
test('a full reason takes the optional chart room when the minimum status band cannot contain it',()=>{
 const a=src.indexOf('const auto maximum = juce::jmax (0, plotRoom.getHeight() - minimumChartRoom)');
 const b=src.indexOf('surface (g, layout.main',a);const branch=src.slice(a,b);
 assert.match(branch,/ordinary \+ 2 > maximum && tight \+ 2 > maximum/);
 assert.match(branch,/const auto fullRoom = plotRoom\.reduced \(0, 1\)/);
 assert.match(branch,/drawGuidance \(fullRoom, fitBody \(preference, fullRoom\)/);
 assert.match(branch,/drawGuidance \(fullRoom[^;]+;\s*return;/);
 assert.match(branch,/drawGuidance \(statusRoom, face/);
});

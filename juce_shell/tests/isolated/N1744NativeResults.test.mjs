import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
test('native capture rejects absent successful COM results before use',()=>{
 const s=readFileSync('juce_shell/src/app_compare/PostAppWinCapture.cpp','utf8');
 assert.match(s,/result = op \? op->GetActivateResult/);
 assert.match(s,/if \(! operation\) return End::unavailable;/);
 assert.match(s,/GetService[\s\S]*?if \(! capture\) return End::unavailable;/);
});
test('capture timestamp is converted only with a positive checked counter',()=>{
 const s=readFileSync('juce_shell/src/app_compare/PostAppWinCapture.cpp.inc','utf8');
 assert.match(s,/QueryPerformanceCounter \(&ticks\) && ticks.QuadPart > 0 && frequency.QuadPart > 0/);
 assert.match(s,/tick100ns = hasPacket \?/);
});

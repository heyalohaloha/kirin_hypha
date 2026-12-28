import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=readFileSync('juce_shell/src/PluginProcessorPrecision.cpp','utf8');
test('missing scratch preserves a detached POST protection fence',()=>{
 const i=src.indexOf('frames > precisionScratchFrames');
 assert.ok(i>=0);
 const body=src.slice(i,src.indexOf('auto clock = readHostProcessClock',i));
 assert.match(src,/return processSignalReleaseOnly \(buffer, SignalEnd::noAudioPath, offline\)/);
 assert.match(body,/if \(unavailable\(\)\)[\s\S]{0,420}feedNoMeasurement[\s\S]{0,140}return;/);
});

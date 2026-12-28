import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const src = readFileSync(new URL('../juce_shell/src/signal/ProductBlockMessage.h',import.meta.url),'utf8');
test('separate Studio AU missing-clock recovery is scoped before the VST3 guard',()=>{
 assert.match(src,/wrapper == 1 && studioDeviceBufferNotice[\s\S]*?BLOCKED STUDIO NO RECENT PROCESSING[\s\S]*?if \(wrapper != 2\) return nullptr/);
});

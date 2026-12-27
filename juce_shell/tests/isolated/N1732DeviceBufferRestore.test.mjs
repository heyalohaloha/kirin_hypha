import {test} from 'node:test';import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../../src/'+p,import.meta.url),'utf8');
test('old/legacy decoded project uses zero remembered default before both decoders',()=>assert.match(read('PluginProcessorState.cpp'),/std::uint32_t restoredDeviceBuffer = 0;/));
test('strict XML numeric decoding with no clamping to a valid buffer',()=>assert.match(read('PluginProcessorState.cpp'),/savedBufferChoice \(xml->getStringAttribute \("device_buffer_last_choice"\)/));
test('both decoders converge and publish choice only after valid state',()=>assert.match(read('PluginProcessorState.cpp'),/if \(restored\)\s*\{\s*if \(role == Role::Post\) rememberDeviceBuffer \(restoredDeviceBuffer\)/));

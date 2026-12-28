import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=readFileSync('juce_shell/src/PluginProcessorState.cpp','utf8');
test('declared nonempty malformed state is reported even if data pointer is missing',()=>{
 assert.match(src,/unreadableProjectState\.store\s*\(\s*!\s*restored\s*&&\s*sizeInBytes\s*>\s*0,/);
 assert.match(src,/data != nullptr && sizeInBytes > 0 && sizeInBytes <= maxProjectStateBytes/);
});

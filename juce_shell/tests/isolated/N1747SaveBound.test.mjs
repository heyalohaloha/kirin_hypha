import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
test('AUTO checks both file lengths before making staging files',()=>{
 const s=readFileSync('juce_shell/src/HyphaMeasureLocalFile.h','utf8').split('inline std::uint8_t writeAutoAndReceipt')[1];
 const bound=s.indexOf('m > maximumResultBytes');
 assert.ok(bound>=0&&bound<s.indexOf('temporarySibling'));
});

import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const get = p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('pending open on a saved file is not reported as an unsaved result, and still cannot launch twice',()=>{
 const o=get('juce_shell/src/HyphaMeasureOpen.h');
 assert.ok(o.includes('state == State::opening ? openingText : "Save a result first."'));
 assert.ok(o.includes('if (state != State::saved || ! isVisible() || ! onOpen) return;'));
 assert.ok(get('juce_shell/src/HyphaJapaneseObservatory.cpp').includes('"Requesting Kirin OS", u8"'));
});

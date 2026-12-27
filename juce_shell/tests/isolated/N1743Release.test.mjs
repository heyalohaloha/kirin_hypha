import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
test('worker retirement discards audio and packet scratch before reuse',()=>{
 const s=readFileSync('juce_shell/src/app_compare/PostAppRateConverter.h','utf8');
 const r=s.slice(s.indexOf('void release()'),s.indexOf('private:',s.indexOf('void release()')));
 for(const x of ['wipeFloats(history);','wipeFloats(out);','bytes[i] = 0;','reset();'])assert.ok(r.includes(x),x);
 assert.match(s,/configure[\s\S]*?release\(\);[\s\S]*?catch \(\.\.\.\) \{ release\(\)/);
});

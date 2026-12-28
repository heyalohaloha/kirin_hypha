import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const src=fs.readFileSync(new URL('../src/HyphaFooterNoticeFont.h',import.meta.url),'utf8');
test('all six approved H769 save and backup notices use measured multiline prose in both languages',()=>{
 const a=src.indexOf('inline bool measureRecoveryNotice');
 const b=src.indexOf('inline bool oneStepRecoveryNotice');
 assert.ok(a>=0 && b>a);
 const part=src.slice(a,b);
 for(const text of ['Saved .hyphameasure, not .csv. Press Save result to save both.','JSON copy saved; no CSV. Copy with a new name.','Neither file was saved. Choose another writable folder with free space.','The result was not saved. Choose another writable folder with free space.','The SOUND result was not saved. Choose another writable folder with free space.','Measurement backup could not be confirmed. Save the result to another writable folder.'])assert.ok(part.includes(text));
 assert.match(part,/text == key \|\| text == i18n::tr \(key\)/);
 assert.match(src.slice(b),/return measureRecoveryNotice \(text\) \|\| text.endsWith/);
 assert.match(src,/return measureRecoveryNotice \(text\) \|\| text == "Measurement result saved locally"/);
 assert.match(src,/const bool readable = isRecoveryNotice \(text\) \|\| measureRecoveryNotice \(text\)/);
});

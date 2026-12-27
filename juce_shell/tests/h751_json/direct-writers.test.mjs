import test from 'node:test';
import assert from 'node:assert/strict';
import {readdirSync, readFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
const root=process.env.H751_SOURCE_ROOT ?? fileURLToPath(new URL('../../..',import.meta.url));
function walk(dir) {
  return readdirSync(dir,{withFileTypes:true}).flatMap(e=>e.isDirectory()
    ? walk(join(dir,e.name)) : e.isFile() && /\.(?:h|hpp|cpp|mm|inc)$/.test(e.name) ? [join(dir,e.name)] : []);
}
test('Hypha JSON output stays behind one classic numeric writer',()=>{
  const src=join(root,'juce_shell/src');
  const approved=join(src,'HyphaJsonText.h');
  const direct=/\b(?:juce\s*::\s*)?JSON\s*::\s*(toString|writeToStream)\s*\(/g;
  const wrapped=/\bhypha\s*::\s*json_text\s*::\s*(toString|writeToStream)\s*\(/g;
  const bad=[];
  let wrappedCount=0, allowedCount=0;
  for(const file of walk(src)) {
    const content=readFileSync(file,'utf8');
    const found=(content.match(direct)??[]).length;
    wrappedCount+=(content.match(wrapped)??[]).length;
    if(file===approved) allowedCount=found;
    else if(found) bad.push([file.slice(src.length+1),found]);
  }
  assert.deepEqual(bad,[]);
  assert.equal(allowedCount,1);
  assert.ok(wrappedCount>=19);
});

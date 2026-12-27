import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {qualifiedWindowsVst3Files} from './windows_vst3_bundle.mjs';
test('Windows shipping module metadata contains no personal build path', t=>{
  const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-meta-'));
  t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
  const bundle=path.join(root,'Kirin Hypha PRE.vst3');
  const put=(relative,content)=>{const p=path.join(bundle,relative); fs.mkdirSync(path.dirname(p),{recursive:true});fs.writeFileSync(p,content);};
  put('Contents/x86_64-win/Kirin Hypha PRE.vst3','inert');
  put('Contents/Resources/moduleinfo.json',JSON.stringify({version:'1.1.60'}));
  assert.equal(qualifiedWindowsVst3Files(bundle,'PRE').length,2);
  put('Contents/Resources/moduleinfo.json',JSON.stringify({path:'C:\\Users\\fixture\\private'}));
  assert.throws(()=>qualifiedWindowsVst3Files(bundle,'PRE'),/Personal build path/);
});

import assert from 'node:assert/strict';
import fs from 'node:fs';
import {qualifiedWindowsVst3Files} from '../windows/windows_vst3_bundle.mjs';
import {mkdtempSync, mkdirSync, writeFileSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {dirname,join} from 'node:path';
import test from 'node:test';
import * as zip from './build_kirin_hypha_windows_vst3_zip.mjs';
import {parseJuceModuleInfo} from '../windows/unsigned_vst3_provenance.mjs';
import {VERSION} from '../windows/build-installer.mjs';
function fixture(t,role){
 const root=mkdtempSync(join(tmpdir(),'h753-test-only-zip-meta-'));
 t.after(()=>rmSync(root,{recursive:true,force:true}));
 const fileName=`Kirin Hypha ${role}.vst3`,dir=join(root,fileName),binary=join(dir,'Contents','x86_64-win',fileName),moduleInfo=join(dir,'Contents','Resources','moduleinfo.json');
 for(const f of [binary,moduleInfo])mkdirSync(dirname(f),{recursive:true});
 writeFileSync(binary,'TEST ONLY no PE');
 const actual=readFileSync(new URL(`../windows/fixtures/juce-moduleinfo-${role}.json5`,import.meta.url),'utf8').replaceAll('1.1.51',VERSION);
 const value=parseJuceModuleInfo(actual);
 const bundle={label:role+' TEST ONLY',fileName,dir,binary,moduleInfo,displayName:`${role} Kirin Hypha`};
 // Direct helper if exported; otherwise execute the original function body only, not packaging.
 const fixed=readFileSync(new URL('./build_kirin_hypha_windows_vst3_zip.mjs',import.meta.url),'utf8');
 const prior=fixed.match(/function verifyBundle\(bundle\) \{([\s\S]+?)\n\}/)?.[1];
 return {actual,value,check(text){writeFileSync(moduleInfo,text);if(zip.verifyBundle)zip.verifyBundle(bundle);else {assert.ok(prior);new Function('fs','qualifiedWindowsVst3Files','VERSION','bundle',prior)(fs,qualifiedWindowsVst3Files,VERSION,bundle);} assert.equal(readFileSync(moduleInfo,'utf8'),text);}};
}
for(const role of ['PRE','POST']) {
 test(`${role}: root version must agree, independently of nested class versions`,t=>{const f=fixture(t,role);f.check(f.actual);const wrong={...f.value,Version:'0.0.0'};assert.throws(()=>f.check(JSON.stringify(wrong,null,2)),/version/i);delete wrong.Version;assert.throws(()=>f.check(JSON.stringify(wrong,null,2)),/version/i);});
 test(`${role}: compact and JUCE trailing commas accepted, wrong class name rejected`,t=>{const f=fixture(t,role);f.check(f.actual);f.check(JSON.stringify(f.value));const wrong={...f.value,Classes:f.value.Classes.map(c=>({...c,Name:'Other TEST ONLY'}))};assert.throws(()=>f.check(JSON.stringify(wrong,null,2)),/name/i);});
}

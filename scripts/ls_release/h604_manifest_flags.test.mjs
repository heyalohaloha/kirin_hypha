import test from 'node:test';
import assert from 'node:assert/strict';
import * as local from './hypha_release_local.mjs';
test('package receipt flags require literal booleans, not coerced manifest data',()=>{
 assert.equal(typeof local.verifiedPackageFlags,'function');
 assert.equal(local.verifiedPackageFlags({signed:true,notarized:true,aaxIncluded:true}),true);
 for(const key of ['signed','notarized','aaxIncluded']){
  for(const value of [false,null,undefined,0,'unknown',{},[]]){
   assert.equal(local.verifiedPackageFlags({...{signed:true,notarized:true,aaxIncluded:true},[key]:value}),false,key);
  }
 }
});
import {mkdtempSync,writeFileSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {requireFreshPackage} from './pkg_release_recovery.mjs';
test('interrupted package preparation preserves pre-existing plain diagnostic bytes',t=>{
 const root=mkdtempSync(join(tmpdir(),'h604-recovery-synthetic-'));
 t.after(()=>rmSync(root,{recursive:true,force:true}));
 const packagePath=join(root,'candidate.pkg'),statePath=join(root,'checkpoint.json');
 const x={packagePath,statePath};
 assert.doesNotThrow(()=>requireFreshPackage(x));
 writeFileSync(statePath,'diagnostic only');
 assert.throws(()=>requireFreshPackage(x),/reconciled or resumed/);
 assert.equal(readFileSync(statePath,'utf8'),'diagnostic only');
});

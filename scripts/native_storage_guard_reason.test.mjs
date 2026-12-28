import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {capture,verify,diagnosticKind} from './native_storage_guard.mjs';
test('changed build-local control remains a failure, gives no protected pathname',t=>{
 const d=fs.mkdtempSync(path.join(os.tmpdir(),'kin-guard-fixture-'));
 t.after(()=>fs.rmSync(d,{recursive:true,force:true}));
 const testRoot=path.join(d,'test-only-protected-root');
 fs.mkdirSync(testRoot);
 const f=path.join(testRoot,'example-private-song');
 fs.writeFileSync(f,'A');
 const baseline=capture([testRoot]);
 verify(baseline,[testRoot]);
 fs.appendFileSync(f,'B');
 assert.throws(()=>verify(baseline,[testRoot]), error=>{
   const fixed=diagnosticKind(error);
   return fixed==='STORAGE_CHANGED_DURING_TEST' && !fixed.includes('example');
 });
 assert.throws(()=>verify(null,[testRoot]), e=>diagnosticKind(e)==='BASELINE_INCOMPATIBLE');
 assert.throws(()=>JSON.parse('{'), e=>diagnosticKind(e)==='BASELINE_MALFORMED');
 assert.equal(fs.readFileSync(f,'utf8'),'AB');
});
test('snapshot race, unsupported entry and FS access remain separate from malformed baseline',()=>{
 const codes=[
 ['protected entry changed while reading','SNAPSHOT_CHANGED_DURING_READ'],
 ['protected entry disappeared while reading','SNAPSHOT_CHANGED_DURING_READ'],
 ['unsupported protected entry type','SNAPSHOT_UNSUPPORTED_ENTRY'],
 ['baseline must not be a symbolic link','BASELINE_LOCATION_REJECTED']];
 for(const [message,code] of codes) assert.equal(diagnosticKind(new Error(message)),code);
 assert.equal(diagnosticKind({code:'EACCES',path:'/test-only/private-song'}),'EACCES');
 assert.equal(diagnosticKind({code:'/test-only/private-song'}),'UNCLASSIFIED');
});

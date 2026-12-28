import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {run} from './native_path_budget.mjs';
test('large ledger deduplicated independently without CMake or CTest',()=>{
 const tmp=fs.mkdtempSync(path.join(os.tmpdir(),'h737-path-'));
 try{
  const root=path.join(tmp,'t'),ledger=path.join(tmp,'ledger');
  run('setup',root,ledger);
  const entries=Array(200000).fill('same/fixture.json');
  entries.push('unique/final.json');
  fs.writeFileSync(path.join(ledger,'large.json'),JSON.stringify(entries));
  const x=run('cleanup',root,ledger);assert.equal(x.count,2);assert.equal(x.violations.length,0);
 }finally{fs.rmSync(tmp,{recursive:true,force:true});}
});

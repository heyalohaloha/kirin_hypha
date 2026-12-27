import fs from 'node:fs';import os from 'node:os';import path from 'node:path';import crypto from 'node:crypto';
import test from 'node:test';import assert from 'node:assert/strict';
import {inventory} from './release_payload_inventory.mjs';
test('read-only inventory includes byte sizes and exact SHA, no link traversal',t=>{
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-inventory-'));t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
 fs.writeFileSync(path.join(root,'sample.bin'),'abc');fs.symlinkSync('sample.bin',path.join(root,'alias'));
 const result=inventory(root);assert.equal(result.length,2);
 assert.equal(result[0].architecture,'not followed');assert.equal(result[0].sha256,null);
 assert.equal(result[1].bytes,3);assert.equal(result[1].sha256,crypto.createHash('sha256').update('abc').digest('hex'));
 assert.deepEqual(result,inventory(root));
});

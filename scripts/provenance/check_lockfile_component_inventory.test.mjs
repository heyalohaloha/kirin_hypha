import assert from 'node:assert/strict';
import test from 'node:test';
import {audit,compareLockInventory} from './check_lockfile_component_inventory.mjs';
test('reviewed full lock and retained notice identities agree without Cargo',()=>{
 const r=audit();assert.equal(r.lockCount,364);assert.equal(r.inventoryCount,364);assert.deepEqual(r.errors,[]);
});
test('stale checksum/source/version and extra or missing inventory rows are refused',()=>{
 const lock='[[package]]\nname = "fixture"\nversion = "1.0.0"\nsource = "registry+example"\nchecksum = "abc"\n';
 const head='kind\tid\tversion\tsource\tdeclared_license\tlock_checksum\tnotice_evidence\n';
 const good='cargo\tfixture@1.0.0\t1.0.0\tregistry+example\tMIT\tabc\tLICENSE\n';
 assert.deepEqual(compareLockInventory(lock,head+good).errors,[]);
 for(const bad of [good.replace('abc','def'),good.replace('registry+example','registry+other'),good.replaceAll('1.0.0','1.0.1'),good.replace('MIT','NOASSERTION'),good+good,''])assert.ok(compareLockInventory(lock,head+bad).errors.length);
});

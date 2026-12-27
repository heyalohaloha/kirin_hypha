import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {inventory,missingSourceReferences,sourceReferences,summarizeCTest,summarizeJUnit} from './ci_job_inventory.mjs';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const files=['.github/workflows/ci.yml','.github/workflows/aax-phase-a.yml','scripts/test_release_source.sh','scripts/test_lightweight_contract.sh'];
const texts=Object.fromEntries(files.map(f=>[f,fs.readFileSync(path.join(root,f),'utf8')]));
test('every explicit source command exists; adjacent test names never skip',()=>{
 assert.deepEqual(missingSourceReferences(root,texts),[]);
 assert.deepEqual(sourceReferences('node --test scripts/a.mjs scripts/b.mjs scripts/c.mjs'),['scripts/a.mjs','scripts/b.mjs','scripts/c.mjs']);
 assert.equal(missingSourceReferences(root,{candidate:'node scripts/__nonexistent__.mjs'}).length,1);
 const refs=sourceReferences(texts[files[0]]);
 assert.ok(refs.includes('scripts/windows/installer_same_scope_recovery.test.mjs'));
 assert.ok(refs.includes('scripts/n1245_bitwig_host_status_notice.test.mjs'));
 const release=sourceReferences(texts[files[2]]);
 assert.ok(release.includes('scripts/ls_release/pkg_recovery_scripts.test.mjs'));
 assert.ok(release.includes('scripts/ls_release/pkg_distribution_checks.test.mjs'));
});
test('inventory retains every independent job and protected aggregate, never invokes commands',()=>{
 const jobs=inventory(Object.fromEntries(files.slice(0,2).map(f=>[f,texts[f]])));
 assert.deepEqual(jobs.map(j=>j.id),['public-history','rust-vendor-oracle','scope','release-source','test','auval-arm64','windows-vst3-preflight','sdk-absence']);
 assert.deepEqual(jobs.find(j=>j.id==='test').needs,['release-source']);
 assert.equal(jobs.find(j=>j.id==='windows-vst3-preflight').timeout,'240');
 assert.match(texts[files[0]],/Require every release source phase[\s\S]*test "\$RELEASE_SOURCE_RESULT" = success/);
 assert.match(texts[files[0]],/auval PRE \(aufx Khpr Kirn\)[\s\S]*?shell: bash[\s\S]*?set -o pipefail/);
});
test('failure summary accepts only known test identifiers and no raw text or pass inference',()=>{
 const text=summarizeCTest('1:kirin_test_a\n2:hypha_test_b\n3:not-product\n4:kirin_abc user data /tmp/private\n1:kirin_test_a\n');
 assert.match(text,/kirin_test_a/);assert.match(text,/hypha_test_b/);assert.doesNotMatch(text,/not-product|private/);
 assert.match(summarizeCTest(''),/not a pass result/);
 const reports=summarizeJUnit(['<testcase name="kirin_a"><failure message="private path"/></testcase><testcase name="kirin_b"><skipped/></testcase>','<testcase name="hypha_f"><error/></testcase><testcase name="unrelated"><failure/></testcase>']);
 assert.deepEqual(reports,[['hypha_f','error'],['kirin_a','failed'],['kirin_b','not run']]);
 assert.doesNotMatch(JSON.stringify(reports),/private|unrelated/);
 assert.match(texts[files[0]],/Summarize Windows failed native contracts[\s\S]*?always\(\)/);
 assert.ok((texts[files[0]].match(/--output-junit/g)||[]).length>=19);
});

import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {execFileSync} from 'node:child_process';
const pathPrefix='crates/kirin_measure/src/';
const get=n=>process.env.H759_BASE
 ? (()=>{try{return execFileSync('git',['-C',process.env.H759_SOURCE,'show',process.env.H759_BASE+':'+pathPrefix+n],{encoding:'utf8',stdio:['ignore','pipe','ignore']})}catch{return ''}})()
 : fs.readFileSync(new URL('../'+pathPrefix+n,import.meta.url),'utf8');
test('Windows new spool kernel lifetime before reader failure and unique generation identity',()=>{
 const w=get('record_spool_windows.rs'); assert.match(w,/FILE_FLAG_DELETE_ON_CLOSE/);
 assert.match(w,/create_new\(true\)\s*\.share_mode\(SHARE\)/);
 assert.match(w,/FILE_SHARE_DELETE/);
 assert.match(w,/open_reader\(&path\)\?/);
 assert.match(w,/current_birth\(\),\s*generation,\s*id,\s*uuid::Uuid::new_v4\(\)/);
 assert.match(get('record_spool.rs'),/let \(mut writer, reader_seed\) = windows::open_spool/);
});
test('legacy scope and bounded exclusive-handle deletion',()=>{
 const w=get('record_spool_windows.rs'); assert.match(w,/ROOT_NAME: &str = "kirin-hypha-record-spool"/);
 assert.match(w,/LEGACY_AGE.*24 \* 60 \* 60/);assert.match(w,/LEGACY_LIMIT: usize = 32/);
 assert.match(w,/now.duration_since\(t\).ok\(\)/);
 assert.match(w,/meta.file_attributes\(\) & FILE_ATTRIBUTE_REPARSE_POINT == 0/);
 assert.match(w,/access_mode\(DELETE \| FILE_READ_ATTRIBUTES\)\s*\.share_mode\(0\)/);
 assert.match(w,/SetFileInformationByHandle\(\s*file.as_raw_handle\(\)/);
 assert.match(w,/fields.next\(\).is_none\(\)/);
 assert.match(w,/removed >= LEGACY_LIMIT/);
});
test('existing bounded non-audio service only; record history recovery not reinstated',()=>{
 const r=get('instance_residue.rs');assert.match(r,/not\(any\(test, feature = "test-support"\)\)/);
 assert.match(r,/crate::record_spool::sweep_managed_legacy\(\)/);
 const w=get('record_writer.rs');assert.match(w,/現行の PRE \/ POST の起動・周期からは呼ばない/);
});
test('POSIX retained existing unlink path',()=>{
 const r=get('record_spool.rs');assert.match(r,/#\[cfg\(unix\)\]\s*let retained_path = \{\s*std::fs::remove_file\(&path\)\?/);
});

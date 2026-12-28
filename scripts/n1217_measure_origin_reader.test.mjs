import assert from 'node:assert/strict';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import {test} from 'node:test';
import {pathToFileURL} from 'node:url';
import {join} from 'node:path';
const local = f => readFileSync(new URL('../'+f, import.meta.url), 'utf8');
const os = process.env.KIRIN_OS_FIXED_FIXTURE_ROOT;
test('normal v1 and v2 emitters share only the display origin aliases', () => {
  assert.match(local('crates/kirin_measure/src/measure_export.rs'), /\("Live", "Ableton Live"\)/);
  assert.match(local('crates/kirin_measure/src/measure_export.rs'), /serialize_with = "write_os_daw_label"/);
  assert.match(local('crates/kirin_measure/src/measure_auto_file_encode.rs'), /os_daw_label\(&os_context.host\)/);
});
if (os) {
 const {readHyphaMeasureResult} = await import(pathToFileURL(join(os,'src/services/hyphaMeasureAutoV2.mjs')));
 const raw = f => readFileSync(join(os,f),'utf8');
 const fix = 'src/components/hyphaDisplay/__fixtures__/';
 const sound = raw(fix+'hypha-1160-sound-logic-au-0555.hyphameasure');
 const signal = raw(fix+'hypha-measure-v1.all-families.json');
 const auto = raw('src/components/hyphaDisplay/__tests__/fixtures/hypha.auto.v2-n806-no-curve.hyphameasure');
 test('normal SOUND entry does not turn source labels or metadata into proof', () => {
   for (const platform of ['darwin','win32']) {
     const v = readHyphaMeasureResult(sound.replace('"Apple Logic"', '"Ableton Live"'), {platform});
     assert.equal(v.state,'ready');
     assert.equal(v.data.origin.daw,'Ableton Live');
     assert.equal(v.data.source.end_sample_exclusive-v.data.source.start_sample,19200);
     const roles = Object.fromEntries(v.data.rows.map(m=>[m.id,m]));
     assert.equal(roles.pre_lufs_m.unit,'LUFS'); assert.equal(roles.post_lufs_m.unit,'LUFS');
     assert.equal(roles.delta_lu.unit,'LU'); assert.ok(roles.delta_lu.summary.value<0);
     assert.equal(v.data.buffer_frames,undefined); assert.equal(v.data.project_hash,undefined);
     assert.equal(readHyphaMeasureResult(sound.replace('"Apple Logic"', '"Live Scanner"'), {platform}).data.origin.daw,null);
     assert.equal(readHyphaMeasureResult(sound.replace('"buffer_frames": 1024','"buffer_frames": 0'),{platform}).state,'invalid');
   }
 });
 test('SIGNAL and AUTO keep mode, rate and nullable states; origin remains display-only',()=>{
   const v1=readHyphaMeasureResult(signal);
   const v2=readHyphaMeasureResult(auto);
   assert.equal(v1.state,'ready'); assert.equal(v2.state,'ready');
   assert.equal(v1.data.source.mode,'signal'); assert.equal(v2.data.source.mode,'signal');
   assert.ok(v1.data.auto===undefined && v2.data.auto!==undefined);
   for(const v of [v1,v2]) {
     assert.ok(v.data.rate>0);
     assert.ok(v.data.rows.length>0);
     assert.ok(v.data.rows.some(r=>r.summary.value===null || Number.isFinite(r.summary.value)));
   }
   const labelled=auto.replace(/("host"\s*:\s*)"[^"]+"/,'$1"Ableton Live"');
   const a=readHyphaMeasureResult(labelled);
   assert.equal(a.state,'ready'); assert.equal(a.data.origin.daw,'Ableton Live');
   assert.equal(a.data.auto.stopped,v2.data.auto.stopped);
   assert.deepEqual(a.data.rows,v2.data.rows);
 });
} else {
}

import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {pathToFileURL} from 'node:url';
import {join} from 'node:path';
const src = p => readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('AAX source label is exact; C++ configured buffer remains separate from the callback',()=>{
  const rust=src('crates/kirin_measure/src/measure_export.rs');
  assert.match(rust,/\("ProTools", "Pro Tools"\)/);
  const c=src('juce_shell/src/signal/ProductControllerObserve.h');
  assert.match(c,/BufferSource::userConfirmed[^]+h\.buffer = buffer.frames/);
  assert.match(src('crates/kirin_hypha_ffi/src/measure_product_signal_file.rs'),/buffer_frames: host.buffer/);
  assert.match(src('crates/kirin_measure/src/measure_auto_session.rs'),/pub buffer_frames: u32/);
});
const root=process.env.KIRIN_OS_N1232_FIXED_ROOT;
if (root) {
 const {readHyphaMeasureResult}=await import(pathToFileURL(join(root,'src/services/hyphaMeasureAutoV2.mjs')));
 const read=p=>JSON.parse(readFileSync(join(root,p),'utf8'));
 const signal=read('src/components/hyphaDisplay/__fixtures__/hypha-measure-v1.all-families.json');
 const auto=read('src/components/hyphaDisplay/__tests__/fixtures/hypha.auto.v2-n806-no-curve.hyphameasure');
 test('normal kirin OS imports the actual formats but rejects an invented buffer-origin field',()=>{
  for(const platform of ['darwin','win32']) for(const base of [signal,auto]){
   const a=structuredClone(base), ctx=a.context??a;
   if(a.context){ctx.host='Pro Tools';ctx.wrapper='aax';}else {a.daw='Pro Tools';a.wrapper='aax';}
   assert.ok(ctx.buffer_frames>0);
   const got=readHyphaMeasureResult(JSON.stringify(a),{platform});
   assert.equal(got.state,'ready'); assert.equal(got.data.origin.daw,'Pro Tools');
   assert.equal(got.data.origin.format,'AAX');assert.equal(got.data.origin.buffer_origin,undefined);
   for(const origin of ['host_reported','user_confirmed',null]) {
    ctx.buffer_origin=origin;
    assert.equal(readHyphaMeasureResult(JSON.stringify(a),{platform}).state,'invalid');
   }
  }
 });
}

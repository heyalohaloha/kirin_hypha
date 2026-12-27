import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import test from 'node:test';

const root=fileURLToPath(new URL('..',import.meta.url));
const file=p=>readFileSync(join(root,p),'utf8');
const walk=p=>readdirSync(join(root,p),{withFileTypes:true}).flatMap(entry=>{
  const q=p+'/'+entry.name;
  return entry.isDirectory()?walk(q):entry.name.endsWith('.rs')?[q]:[];
});
const crate=n=>'crates/'+n;
const packages=['hypha_gui','hypha_pre','hypha_post','kirin_measure','kirin_hypha_ffi'];
const cfg='#[cfg(feature = "u07q")]';
const fixtureGate='#[cfg(feature = "native-test-support")]';
const devGate='#[cfg(all(debug_assertions, feature = "measure-dev-boundary"))]';
const rustLineGuard=/^(?:#\[[^\n]+\]\n)*(?:pub(?:\([^)]*\))? )?(?:(?:unsafe|const|async) )*fn \w+\(/gm;
function qualifiedCallsMissingGuard(source) {
  const owners=[...source.matchAll(rustLineGuard)];
  const missing=[];
  for (let i=0;i<owners.length;i++){
    const owner=owners[i];
    const body=source.slice(owner.index+owner[0].length,owners[i+1]?.index);
    if (/(^|[^\w])qualification_pair\s*\(/m.test(body) && !owner[0].includes(cfg))
      missing.push(owner[0].split('\n').at(-1));
  }
  return missing;
}
function featuresIn(manifest){
  // Stop only at a section header, not at the end of a line when using /m.
  const body=manifest.split(/^\[features\]\s*$/m)[1]?.split(/^\[/m)[0]??'';
  return new Set([...body.matchAll(/^([\w-]+)\s*=/gm)].map(m=>m[1]));
}
function mentionedFeatures(source) {
  const attributes=[...source.matchAll(/^\s*#!?\[cfg(?:_attr)?\(([\s\S]*?)\)\s*\]/gm)];
  return attributes.flatMap(m=>[...m[1].matchAll(/\bfeature\s*=\s*"([^"]+)"/g)].map(n=>n[1]));
}
const references=p=>mentionedFeatures(file(p));

test('workspace source, tests and examples only use declared local feature names',()=>{
  assert.deepEqual(mentionedFeatures('#![cfg(all(feature = \"x\",\n feature = \"y\"))]'),['x','y']);
  const count={};
  for (const pkg of packages) {
    const paths=walk(crate(pkg));const features=featuresIn(file(crate(pkg)+'/Cargo.toml'));
    assert.ok(paths.length>0,pkg);
    for (const p of paths) for (const key of references(p)) {
      assert.ok(features.has(key),p+': '+key+' is not declared by '+pkg);
      count[key]=(count[key]??0)+1;
    }
  }
  for(const key of ['u07q','test-support','native-test-support','measure-dev-boundary'])
    assert.ok(count[key]>0,key+' inventory unexpectedly empty');
});

test('u07q callers keep the narrow feature on tests and production module edge',()=>{
  const src=crate('kirin_measure')+'/src/';
  const callers=walk(crate('kirin_measure')).filter(name=>/\bqualification_pair\s*\(/.test(file(name)));
  const only=src+'measure_probe_qualification.rs';
  assert.ok(file(only).includes(cfg+'\npub fn qualification_pair('));
  const tests=callers.filter(path=>path!==only);
  for(const fileName of ['measure_probe_qualification_tests_hosts.rs','measure_probe_qualification_tests.rs',
      'measure_probe_qualification_windows_tests.rs','measure_probe_qualification_exact_fixture_tests.rs'])
    assert.ok(tests.includes(src+fileName),fileName);
  for(const p of tests)
    assert.deepEqual(qualifiedCallsMissingGuard(file(p)),[],p);
  const ffi=crate('kirin_hypha_ffi')+'/src/';
  const call=ffi+'measure_u07q.rs';
  const ffiCallers=walk(crate('kirin_hypha_ffi')).filter(p=>/\bqualification_pair\s*\(/.test(file(p)));
  assert.deepEqual(ffiCallers,[call]);
  assert.match(file(ffi+'measure_signal_rt_trial.rs'),/#\[cfg\(feature = "u07q"\)\]\s*#\[path = "measure_u07q.rs"\]\s*pub\(super\) mod u07q;/);
  assert.match(file(ffi+'measure_signal_rt_trial.rs'),/#\[cfg\(not\(feature = "u07q"\)\)\]\s*#\[no_mangle\]\s*pub extern "C" fn kirin_hypha_product_signal_boundary_v1/);
  // Same shape as the prior regression: mark exactly one call owner unguarded in memory.
  const hosts=file(src+'measure_probe_qualification_tests_hosts.rs');
  const injected=hosts.replace(cfg+'\n','');
  assert.notEqual(hosts,injected);
  assert.equal(qualifiedCallsMissingGuard(injected).length,1);
});

test('other fixture and development seams retain their own gates (no wider feature exports)',()=>{
  const pkg=crate('kirin_hypha_ffi');
  const manifest=file(pkg+'/Cargo.toml');
  for(const mapping of [
    'u07q = ["kirin_measure/u07q"]',
    'native-test-support = ["kirin_measure/test-support"]'])
    assert.ok(manifest.includes(mapping),mapping);
  assert.ok(file(pkg+'/src/lib.rs').includes(devGate+'\npub mod measure_probe_dev;'));
  assert.ok(file(pkg+'/src/optional_analysis_clock.rs').includes(fixtureGate));
  const fixture=file(pkg+'/src/pair_control_ffi.rs');
  assert.equal(fixture.split(fixtureGate).length-1,3);
  for (const name of ['idle_record_notice','record_auxiliary_cuts','record_loop_wrap','record_pass_end_slots','record_stop_display','record_offline_after_loop'])
    assert.match(file(pkg+'/tests/'+name+'.rs'),/#!\[cfg\(feature = "native-test-support"\)\]/);
  assert.match(file(crate('kirin_measure')+'/Cargo.toml'),/\[dev-dependencies\][\s\S]*kirin_measure = \{ path = "\.", features = \["test-support"\] \}/);
});

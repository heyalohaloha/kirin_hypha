import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFile, open } from 'node:fs/promises';
import { join, resolve, posix, win32 } from 'node:path';
import { pathToFileURL } from 'node:url';
import test from 'node:test';

const cases = [
  ['mac', 'darwin', 'Logic', 'AU'],
  ['mac-vst3', 'darwin', 'Studio Pro', 'VST3'],
  ['win', 'win32', 'Cubase', 'VST3'],
  ['mac-aax', 'darwin', 'Pro Tools', 'AAX'],
  ['win-reaper', 'win32', 'REAPER', 'VST3'],
  ['win-sonar', 'win32', 'Sonar', 'VST3'],
];
const modes = ['sound', 'signal', 'auto'];
const matrix = cases.flatMap(host => modes.map(mode => [...host, mode]));
const osRoot = process.env.KIRIN_HYPHA_FIVE_HOST_OS_SNAPSHOT;
const fixtures = process.env.KIRIN_HYPHA_FIVE_HOST_FIXTURES;
const origin = process.env.KIRIN_HYPHA_FIVE_HOST_FIXTURE_PROVENANCE;
const currentWriter = 'v392-rust-writer-fixture';
const pin = '84e900130264ecfa42a5f2d4b488d34a48d181ba';
const manifest = {
  'hyphaMeasureLaunch.cjs':'65f7f5c6d9ede8866a5d8c3c1443e3a5472141c8',
  'hyphaMeasureAutoV2.mjs':'bcc210d9828ead6d654aa4bd3e34866d25cfad4f',
  'hyphaMeasureResultV1.mjs':'b61cbe7c93ac8c96ab1028636847ad7f9a114ba7',
  'hyphaAutoInventory.mjs':'abb65ac218f08174d8d644bcf4b0eb2941840d81',
};
const blob = bytes => createHash('sha1').update('blob '+bytes.length+'\0').update(bytes).digest('hex');
const digest = bytes => createHash('sha256').update(bytes).digest('hex');
const rows = data => data.rows.map(r => [r.id,r.unit,r.summary.value,r.summary.state]);
const fromV1 = doc => doc.results.map(r => [r.id,r.unit,r.value,r.state]);
const ordered = array => array.map(v=>JSON.stringify(v)).sort();

function pickerPathFor(platform, filename) {
  if (platform === 'win32') return win32.join('C:\\TEST ONLY Hypha', filename);
  assert.equal(platform, 'darwin');
  return posix.join('/TEST ONLY Hypha', filename);
}
test('picker fixtures follow the target platform, not the machine running Node', () => {
  const filename = 'test measure-01.hyphameasure';
  assert.equal(pickerPathFor('win32', filename), 'C:\\TEST ONLY Hypha\\'+filename);
  assert.equal(pickerPathFor('darwin', filename), '/TEST ONLY Hypha/'+filename);
  assert.equal(posix.isAbsolute(pickerPathFor('win32', filename)), false);
  assert.equal(win32.parse(pickerPathFor('win32', filename)).root, 'C:\\');
  assert.throws(() => pickerPathFor('linux', filename));
});

test('six-host registration is distinct from seven Rust fixture variants and no default device is opened', async () => {
  assert.equal(matrix.length, 18);
  assert.equal(new Set(matrix.map(v=>v[0])).size, 6);
  assert.equal(new Set(matrix.map(v=>v[2])).size, 6);
  assert.equal(Object.keys(manifest).length, 4);
  assert.ok(matrix.find(v=>v[0]==='win-reaper' && v[2]==='REAPER'));
  assert.deepEqual(cases.at(-1), ['win-sonar', 'win32', 'Sonar', 'VST3']);
  assert.equal(Boolean(osRoot),Boolean(fixtures),'require both supplied snapshots');
  if (osRoot) assert([currentWriter,'v389-rust-writer-fixture','historical-reader-control'].includes(origin),
    'explicit provenance is mandatory; the label is not independent writer/build proof');
});
function checkSonarExport(doc, mode, provenance) {
  assert.equal(mode==='auto'?doc.context.os:doc.os,'windows');
  assert.equal(mode==='auto'?doc.context.wrapper:doc.wrapper,'vst3');
  if (mode==='auto') {
    // Current AUTO writes the same display label as v1. Keep the older reader inputs exact.
    assert.equal(doc.context.host, provenance === currentWriter ? 'Cakewalk Sonar' : 'Sonar.exe');
    assert.equal(doc.context.daw_version,'2026.10'); // TEST ONLY example version
  } else {
    assert.equal(doc.daw,'Cakewalk Sonar'); // v1 records DAW name, not DAW version
  }
}

test('Sonar export retains the saved display name and AUTO version', () => {
  const context = {os:'windows', wrapper:'vst3', host:'Cakewalk Sonar', daw_version:'2026.10'};
  checkSonarExport({context}, 'auto', currentWriter);
  const legacy = {context:{...context, host:'Sonar.exe'}};
  assert.throws(() => checkSonarExport(legacy, 'auto', currentWriter), assert.AssertionError);
  for (const control of ['v389-rust-writer-fixture','historical-reader-control']) {
    checkSonarExport(legacy, 'auto', control);
    assert.throws(() => checkSonarExport({context}, 'auto', control), assert.AssertionError);
  }
});

// The Rust fixture writer can be checked independently of the external reader snapshot.
if (process.env.KIRIN_HYPHA_TEST_OS_ROUNDTRIP_DIR) test('current Rust writer emits all 18 reader inputs', async () => {
  const dir = process.env.KIRIN_HYPHA_TEST_OS_ROUNDTRIP_DIR;
  for (const [stem,platform,,format,mode] of matrix) {
    const doc = JSON.parse(await readFile(join(dir, stem+'-'+mode+'.hyphameasure'), 'utf8'));
    const meta = mode === 'auto' ? doc.context : doc;
    assert.equal(meta.os, platform === 'darwin' ? 'macos' : 'windows');
    assert.equal(meta.wrapper, format.toLowerCase());
    assert.equal(meta.hypha_version, '1.1.60');
    if (mode === 'auto') assert.equal(doc.schema, 'hypha.auto.v2');
    else {
      assert.equal(doc.schema_version, 1);
      assert.equal(doc.source.mode, mode);
    }
    if (stem === 'win-sonar') checkSonarExport(doc, mode, currentWriter);
  }
});

test('snapshot blobs are exact and canonical result bytes read through the ordinary picker + reader', {skip:!osRoot||!fixtures}, async t=>{
  const base = resolve(osRoot,'src/services');
  for (const [name,want] of Object.entries(manifest)) assert.equal(blob(await readFile(join(base,name))),want,name);
  const url = file => pathToFileURL(join(base,file));
  const {readHyphaMeasureResult: parse} = await import(url('hyphaMeasureAutoV2.mjs'));
  const {readHyphaMeasurePickerResult: pick} = (await import(url('hyphaMeasureLaunch.cjs'))).default;
  for(const [stem,platform,daw,format,mode] of matrix) await t.test(stem+'/'+mode,async()=>{
    const filename = stem+'-'+mode+'.hyphameasure';
    const local = resolve(fixtures, filename);
    const original = await readFile(local);
    const dialogPath = pickerPathFor(platform, filename);
    let opened = 0;
    const chosen = await pick({canceled:false,filePaths:[dialogPath]}, {
      platform,openFile: requested => {
        assert.equal(requested, dialogPath);
        ++opened;
        return open(local, 'r');
      },
    });
    assert.equal(chosen.error,undefined);
    assert.ok(opened >= 1 && opened <= 2, 'only the documented stat retry may open again');
    assert.equal(chosen.name, filename);
    assert.equal(chosen.readPlatform, platform === 'win32' ? 'win32' : undefined);
    assert.deepEqual(Buffer.from(chosen.text,'utf8'),original,'exact UTF-8 fixture readback');
    const r = parse(chosen.text,{platform:chosen.readPlatform});
    assert.equal(r.state,'ready');
    const doc = JSON.parse(chosen.text);
    const data = r.data;
    if (stem==='win-sonar') checkSonarExport(doc, mode, origin);
    assert.deepEqual(data.origin,{daw,format,hyphaVersion:'1.1.60'});
    assert.equal(data.rate,mode==='auto'?doc.context.sample_rate:doc.sample_rate_hz);
    assert.equal(data.measuredAtMs,doc.measured_at_unix_ms);
    if(mode==='auto') {
      assert.equal(doc.schema,'hypha.auto.v2');
      assert.equal(data.source.mode,'signal'); // AUTO uses a signal but is not a v1 SIGNAL result.
      assert.equal(data.auto.stopped,doc.stopped); // partial exported result, not a transport receipt
      assert.equal(data.auto.total,doc.states.length);
      assert.equal(data.auto.measured,doc.states.filter(s=>s!=='not_measured'&&s!=='changed').length);
      assert.equal(data.auto.notMeasured,doc.states.filter(s=>s==='not_measured').length);
      const raw = Object.values(doc.reports).flatMap(report=>report.metrics).map(m=>[m.name,m.unit,m.value,m.state]);
      assert.deepEqual(ordered(rows(data).filter(row=>row[0]!=='curve')),ordered(raw));
    } else {
      assert.equal(doc.schema_version,1);
      assert.equal(data.auto,undefined);
      assert.deepEqual(data.source,doc.source);
      assert.equal(data.source.mode,mode);
      assert.deepEqual(ordered(rows(data)),ordered(fromV1(doc)));
      if(mode==='signal'){
        assert.deepEqual(data.signalPlan,{
          kind:doc.plan.signal,frequencyCount:doc.plan.frequencies_hz.length,
          levelCount:doc.plan.levels_dbfs.length,repeats:doc.plan.repeats,
        });
      }
    }
    assert.equal(parse(chosen.text.slice(0,-5),{platform}).state,'invalid');
    const incompatible={...doc}; if(mode==='auto') incompatible.schema='hypha.auto.v987'; else incompatible.schema_version=987;
    assert.equal(parse(JSON.stringify(incompatible),{platform}).state,'unsupported');
    const altered=Buffer.concat([original,Buffer.from('\n')]);
    assert.notEqual(digest(altered),digest(original),'different original bytes remain different even if projection looks the same');
    assert.deepEqual(parse(altered.toString('utf8'),{platform}),r);
    assert.deepEqual(await readFile(local),original,'candidate readback cannot change input');
    t.diagnostic([pin,origin,daw,mode,digest(original),data.rows.length].join('\t'));
  });
});

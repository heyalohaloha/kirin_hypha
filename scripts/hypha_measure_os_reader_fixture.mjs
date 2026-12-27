// Opt-in contract test against an independently supplied, pinned Kirin OS
// checkout/archive. Use synthetic fixtures produced by n900_portable_post_fixture_matrix.
// Usage: node scripts/hypha_measure_os_reader_fixture.mjs OS_ROOT FIXTURE_DIR [--baseline|--matrix]
import assert from 'node:assert/strict';
import { mkdir, mkdtemp, open, readFile, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { execFileSync } from 'node:child_process';
import { pathToFileURL } from 'node:url';

// Inspect a separately saved, unmodified SOUND/SIGNAL result. This reader has
// no code to make a native run, write its result, or certify the DAW.
if (process.argv[2] === '--picker-failure-controls') {
  const [os, fixed] = process.argv.slice(3);
  assert(process.argv.length === 5 && os && fixed);
  assert.equal(execFileSync('git', ['-C', os, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), fixed);
  const m = 'src/services/hyphaMeasureLaunch.cjs';
  const reader = resolve(os, m);
  assert.deepEqual(await readFile(reader), execFileSync('git', ['-C',os,'show',fixed+':'+m]));
  const {readHyphaMeasurePickerResult: pick} = (await import(pathToFileURL(reader))).default;
  let failures=0, cancellations=0;
  // Injection is only at the synthetic picker source. Do not fill a disk or change permissions.
  for (const platform of ['darwin', 'win32']) {
    for (const error of ['ENOENT', 'EACCES', 'EIO']) {
      const portable = platform === 'darwin' ? join(tmpdir(), 'TEST ONLY 測定結果.hyphameasure')
        : 'C:/KirinFixture/TEST ONLY 測定結果.hyphameasure';
      let attempts = 0;
      const result = await pick({ canceled: false, filePaths: [portable] }, {
        platform, openFile: async requested => {
          assert.equal(requested, portable);
          ++attempts; throw Object.assign(new Error('isolated unreadable'), { code: error });
        },
      });
      assert.equal(attempts, 1);
      assert.equal(result.canceled, undefined);
      assert.ok(result.error && result.text === undefined);
      failures++;
    }
    let calls = 0;
    assert.deepEqual(await pick({ canceled: true, filePaths: [] }, {
      platform, openFile: async () => { ++calls; return null; },
    }), { canceled: true });
    assert.equal(calls, 0);
    cancellations++;
  }
  console.log(JSON.stringify({reader:fixed, failures, cancellations, nativeWriterOrUI:false}));
} else if (process.argv[2] === '--reader-rate-controls') {
  const [os, fixed, fixtures] = process.argv.slice(3);
  assert(process.argv.length === 6 && os && fixed && fixtures);
  assert.equal(execFileSync('git', ['-C', os, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), fixed);
  const modules = ['hyphaMeasureLaunch.cjs','hyphaMeasureAutoV2.mjs','hyphaMeasureResultV1.mjs','hyphaAutoInventory.mjs'];
  for (const m of modules) {
    const src = 'src/services/' + m;
    assert.deepEqual(await readFile(resolve(os, src)), execFileSync('git', ['-C',os,'show',fixed+':'+src]));
  }
  const href = m => pathToFileURL(resolve(os, 'src/services', m)).href;
  const { readHyphaMeasureResult: read } = await import(href(modules[1]));
  let count=0;
  for (const [file,platform] of [['mac','darwin'],['win','win32']]) {
    for (const mode of ['auto','signal','sound']) {
      const raw=await readFile(join(fixtures,file+'-'+mode+'.hyphameasure'),'utf8');
      for (const rate of [44100,48000,88200,96000,176400,192000]) {
        const item=JSON.parse(raw);
        if (mode==='auto') item.context.sample_rate=rate;
        else item.sample_rate_hz=rate;
        if (mode==='sound') {
          item.source.end_sample_exclusive=item.source.start_sample+rate*0.4;
          item.plan.duration_samples=rate*0.4;
        }
        item.pair_name=42;
        assert.equal(read(JSON.stringify(item),{platform}).state,'invalid');
        for (const name of ['TEST ONLY Reference','試験用 音量差']) {
          item.pair_name=name;
          const parsed=read(JSON.stringify(item),{platform});
          assert.equal(parsed.state,'ready',file+' '+mode+' '+rate);
          assert.equal(parsed.data.rate,rate);
          count++;
        }
      }
    }
  }
  console.log(JSON.stringify({reader:fixed,syntheticRateAndNameCells:count,wrongNameTypeRefused:count/2,sourceChannels:'not in this fixture contract; do not score mono or stereo from metadata'}));
} else if (process.argv[2] === '--signal-path-controls') {
  const [os, fixedOsCommit, macFixture, winFixture] = process.argv.slice(3);
  assert(process.argv.length === 7 && os && fixedOsCommit && macFixture && winFixture,
    'usage: --signal-path-controls OS_ROOT OS_COMMIT SYNTHETIC_MAC_SIGNAL SYNTHETIC_WIN_SIGNAL');
  assert.equal(execFileSync('git', ['-C', os, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), fixedOsCommit);
  const readers = ['hyphaMeasureLaunch.cjs', 'hyphaMeasureAutoV2.mjs',
    'hyphaMeasureResultV1.mjs', 'hyphaAutoInventory.mjs'];
  for (const name of readers) {
    const file = 'src/services/' + name;
    assert.deepEqual(await readFile(resolve(os, file)), execFileSync('git', ['-C', os, 'show', fixedOsCommit + ':' + file]));
  }
  const url = name => pathToFileURL(resolve(os, 'src/services', name)).href;
  const {readHyphaMeasurePickerResult: pick} = (await import(url(readers[0]))).default;
  const {readHyphaMeasureResult: parse} = await import(url(readers[1]));
  const root = await mkdtemp(join(tmpdir(), 'hypha-signal-paths-'));
  const name = 'TEST ONLY 測定結果 同名.hyphameasure';
  try {
    for (const [platform, fixture] of [['darwin', macFixture], ['win32', winFixture]]) {
      const raw = await readFile(resolve(fixture), 'utf8');
      const base = join(root, platform);
      const a = join(base, 'complete', name), b = join(base, 'interrupted', name);
      await mkdir(join(base, 'complete'), {recursive:true}); await mkdir(join(base, 'interrupted'));
      await writeFile(a, raw, {flag:'wx'}); await writeFile(b, raw.slice(0, raw.length / 2), {flag:'wx'});
      for (const [local, expected, folder] of [[a, 'ready', 'complete'], [b, 'invalid', 'interrupted'], [a, 'ready', 'complete']]) {
        const chosen = platform === 'win32' ? 'C:/KirinFixture/' + folder + '/' + name : local;
        const picked = await pick({canceled:false,filePaths:[chosen]}, {
          platform, openFile: path => { assert.equal(path,chosen); return open(local,'r'); },
        });
        assert.equal(picked.name, name);
        const result = parse(picked.text, {platform:picked.readPlatform});
        assert.equal(result.state, expected);
        if (expected === 'ready') assert.equal(result.data.source.mode,'signal');
      }
      const cancelled = await pick({canceled:true, filePaths:[]}, {
        platform, openFile: () => assert.fail('cancelled result may not open a file'),
      });
      assert(!cancelled?.text);
      assert.equal(await readFile(a,'utf8'), raw);
    }
    console.log(JSON.stringify({reader:fixedOsCommit, pathControls:8, proof:'synthetic; no DAW or native picker UI'}));
  } finally { await rm(root,{recursive:true,force:true}); }
} else if (['--observed-signal', '--observed-sound'].includes(process.argv[2])) {
  const mode = process.argv[2] === '--observed-sound' ? 'sound' : 'signal';
  const [os, fixedOsCommit, selected, expectation] = process.argv.slice(3);
  assert(process.argv.length === 7 && os && fixedOsCommit && selected && expectation,
    'usage: --observed-{signal|sound} OS_ROOT OS_COMMIT RESULT.hyphameasure EXPECTED.json');
  const head = execFileSync('git', ['-C', os, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim();
  assert.equal(head, fixedOsCommit, 'use the pinned OS checkout');
  // The picked document uses the v1 reader through both wrapper modules.
  const readers = ['hyphaMeasureLaunch.cjs', 'hyphaMeasureAutoV2.mjs',
    'hyphaMeasureResultV1.mjs', 'hyphaAutoInventory.mjs'];
  for (const name of readers) {
    const file = 'src/services/' + name;
    const committed = execFileSync('git', ['-C', os, 'show', fixedOsCommit + ':' + file]);
    assert.deepEqual(await readFile(resolve(os, file)), committed, 'use the pinned ' + name);
  }
  const moduleUrl = name => pathToFileURL(resolve(os, 'src/services', name)).href;
  const {readHyphaMeasurePickerResult: pick} = (await import(moduleUrl(readers[0]))).default;
  const {readHyphaMeasureResult: parse} = await import(moduleUrl(readers[1]));
  const expected = JSON.parse(await readFile(resolve(expectation), 'utf8'));
  assert(['darwin', 'win32'].includes(expected.platform), 'the observed platform is required');
  assert(['AU', 'VST3', 'AAX'].includes(expected.origin?.format), 'the observed format is required');
  assert(expected.platform !== 'win32' || expected.origin.format !== 'AU', 'AU is Mac only');
  assert(typeof expected.origin?.daw === 'string' && expected.origin.daw && expected.origin.hyphaVersion === '1.1.60');
  assert(Number.isInteger(expected.rate) && expected.rate > 0 && Array.isArray(expected.rows) && expected.rows.length > 0);
  assert.equal(typeof expected.captureCondition, 'string', 'describe the independently observed condition');

  // Normal native path only. Importing an artifact onto another OS is a
  // different test, not a replacement for the actual OS picker receipt.
  assert.equal(process.platform, expected.platform,
    'reader and capture platform differ; keep this case Not Run on this OS');
  const normalPath = resolve(selected);
  const opened = await pick({canceled: false, filePaths: [normalPath]});
  assert(opened?.text && !opened.error, 'normal OS reader did not open the original file');
  const result = parse(opened.text, {platform: opened.readPlatform});
  assert.equal(result.state, 'ready');
  assert.deepEqual(result.data.origin, expected.origin);
  assert.equal(result.data.rate, expected.rate);
  assert.equal(result.data.source.mode, mode);
  if (mode === 'sound') {
    assert(Number.isSafeInteger(expected.source?.start_sample)
        && Number.isSafeInteger(expected.source?.end_sample_exclusive),
      'provide the separately recorded SOUND window');
    assert.deepEqual(result.data.source, {
      mode, start_sample: expected.source.start_sample,
      end_sample_exclusive: expected.source.end_sample_exclusive,
    });
    const signedSound = [['pre_lufs_m', 'LUFS'], ['post_lufs_m', 'LUFS'], ['delta_lu', 'LU']];
    assert.deepEqual(expected.rows.map(row => row.slice(0, 2)), signedSound);
    assert(expected.rows.every(row => Number.isFinite(row[2]) && row[3] === 'measured'));
  }
  const rows = result.data.rows.map(row => [row.id, row.unit, row.summary.value, row.summary.state]);
  assert.equal(new Set(rows.map(x => x[0])).size, rows.length);
  const indexed = new Map(rows.map(row => [row[0], row]));
  for (const [id, unit, value, state, tolerance = 0] of expected.rows) {
    assert(typeof id === 'string' && typeof unit === 'string' && typeof state === 'string');
    const observed = indexed.get(id);
    assert(observed, 'missing independently observed row: ' + id);
    assert.equal(observed[1], unit);
    assert.equal(observed[3], state);
    assert(Number.isFinite(tolerance) && tolerance >= 0);
    if (value === null) assert.equal(observed[2], null);
    else assert(Number.isFinite(value) && Number.isFinite(observed[2])
      && Math.abs(observed[2] - value) <= tolerance, 'value differs: ' + id);
  }
  console.log(JSON.stringify({reader: fixedOsCommit, artifact: opened.name, mode,
    ...(mode === 'sound' ? { source: result.data.source } : {}),
    observedByReader: rows, upstreamAndGui: 'not attested by this reader'}));
} else {
const [os, dir, comparison] = process.argv.slice(2);
assert(os && dir && (!comparison || comparison === '--baseline' || comparison === '--matrix'));
const matrix = comparison === '--matrix';
const url = name => pathToFileURL(resolve(os, 'src/services', name)).href;
const { readHyphaMeasureLaunch, readHyphaMeasurePickerResult, createLatestMeasureReceipt } =
  (await import(url('hyphaMeasureLaunch.cjs'))).default;
if (matrix) assert.equal(typeof readHyphaMeasurePickerResult, 'function', '--matrix requires the updated Kirin OS reader');
const { readHyphaMeasureResult } = await import(url('hyphaMeasureAutoV2.mjs'));

const measurements = ['auto', 'sound', 'signal'];
const rows = [
  ['mac', 'darwin', 'Logic', 'AU'],
  ['win', 'win32', comparison === '--baseline' ? null : 'Cubase', 'VST3'],
  ...(matrix ? [
    ['mac-vst3', 'darwin', 'Studio Pro', 'VST3'],
    ['mac-aax', 'darwin', 'Pro Tools', 'AAX'],
    ['win-aax', 'win32', 'Pro Tools', 'AAX'],
  ] : []),
];
for (const [target, platform, family, format] of rows) {
  for (const mode of measurements) {
    const fixture = `${target}-${mode}.hyphameasure`;
    const raw = await readFile(join(dir, fixture), 'utf8');
    const unicodeName = `TEST ONLY 音量 ${fixture}`;
    await writeFile(join(dir, unicodeName), raw, { flag: 'wx' });
    const localPath = resolve(dir, unicodeName);
    const portablePath = platform === 'win32' ? 'C:/KirinFixture/' + unicodeName : localPath;
    const launch = matrix
      ? await readHyphaMeasurePickerResult({ canceled: false, filePaths: [portablePath] }, {
        platform,
        openFile: requested => {
          assert.equal(requested, portablePath);
          return open(localPath, 'r');
        },
      })
      : await readHyphaMeasureLaunch(localPath, { platform });
    assert.equal(launch.name, unicodeName);
    assert.equal(launch.text, raw);
    assert.equal(launch.readPlatform, platform === 'win32' ? 'win32' : undefined);
    const good = readHyphaMeasureResult(launch.text, { platform: launch.readPlatform });
    assert.equal(good.state, 'ready', fixture);
    assert.deepEqual(good.data.origin, { daw: family, format, hyphaVersion: '1.1.60' });
    assert.equal(good.data.rate, 48000);
    const parse = text => readHyphaMeasureResult(text, { platform });
    const edit = (transform, state, reason) => {
      const doc = JSON.parse(raw);
      transform(doc);
      const result = parse(JSON.stringify(doc));
      assert.equal(result.state, state, `${fixture}: ${transform}`);
      if (reason) assert.equal(result.reason, reason);
      return result;
    };
    assert.equal(parse('').state, 'invalid');
    assert.equal(parse(raw.slice(0, raw.length / 2)).state, 'invalid');
    assert.equal(parse('\uFEFF' + raw).state, platform === 'win32' ? 'ready' : 'invalid');
    assert.equal(parse('audio,expected\n44100,0').state, 'invalid');

    if (mode === 'auto') {
      assert.equal(good.data.auto.stopped, true);
      assert.ok(good.data.auto.notMeasured > 0);
      assert.ok(good.data.auto.measuredWithoutCurve.some(row => row.count > 0));
      assert.deepEqual(good.data.rows.map(row => [row.id, row.unit, row.summary.value, row.curve.length]),
        [['loopback', 'samples', 4, 0]]);
      assert.equal(good.data.source.mode, 'signal'); // shared plot projection, AUTO comes from auto data
      edit(d => { delete d.stopped; }, 'invalid');
      edit(d => { d.context.buffer_frames = null; }, 'invalid');
      edit(d => { delete d.reports; }, 'invalid');
      edit(d => { d.context.post_instance_id = d.context.pre_instance_id; }, 'invalid');
      edit(d => { d.schema = 'hypha.auto.v1'; }, 'unsupported');
      edit(d => { d.schema = 'hypha.auto.v3'; }, 'unsupported');
      assert.equal(parse(await readFile(join(dir, `${target}-auto.csv`), 'utf8')).state, 'invalid');
    } else {
      assert.equal(good.data.source.mode, mode);
      edit(d => { d.schema_version = 0; }, 'unsupported');
      edit(d => { d.schema_version = 2; }, 'unsupported');
      edit(d => { delete d.schema_version; }, 'invalid');
      edit(d => { d.buffer_frames = 0; }, 'invalid');
      edit(d => { d.post_instance_id = d.pre_instance_id; }, 'invalid');
      if (mode === 'sound') {
        assert.deepEqual(good.data.source, { mode: 'sound', start_sample: -9600, end_sample_exclusive: 9600 });
        assert.deepEqual(good.data.rows.map(row => [row.id, row.unit, row.summary.value]),
          [['pre_lufs_m', 'LUFS', -23], ['post_lufs_m', 'LUFS', -29], ['delta_lu', 'LU', -6]]);
        edit(d => { d.results.pop(); }, 'invalid', 'sound-delta-missing');
        edit(d => { d.results[0].value = null; }, 'invalid', 'sound-levels-missing');
        edit(d => { d.results[2].unit = 'LUFS'; }, 'invalid', 'sound-unit');
        edit(d => { d.results[2].value = -3; }, 'invalid', 'sound-delta-mismatch');
        edit(d => { d.source.end_sample_exclusive--; }, 'invalid');
      } else {
        assert.deepEqual(good.data.rows.map(row => [row.id, row.unit, row.summary.value, row.summary.state]),
          [['gain', 'dB', -6, 'measured'], ['phase', 'deg', null, 'not_measured']]);
        edit(d => { delete d.plan.signal; }, 'invalid');
        edit(d => { d.plan.signal = 'pink'; d.plan.seed = null; }, 'invalid');
        edit(d => { d.plan.signal = 'steps'; }, 'invalid');
        edit(d => { d.results[1].value = 0; }, 'invalid');
      }
    }
    const origin = JSON.parse(raw);
    const originKey = mode === 'auto' ? 'host' : 'daw';
    const replaceOrigin = (doc, label) => { (mode === 'auto' ? doc.context : doc)[originKey] = label; };
    for (const label of ['Unknown host', 'Cubase16 Scanner.exe', 'C:\\Apps\\Cubase16.exe']) {
      replaceOrigin(origin, label);
      assert.equal(parse(JSON.stringify(origin)).data.origin.daw, null);
    }
    replaceOrigin(origin, 'Pro Tools Developer');
    assert.equal(parse(JSON.stringify(origin)).data.origin.daw, matrix ? 'Pro Tools' : null);
    console.log(`${fixture}: ${good.state} origin=${family ?? 'blank'}/${format}; positive, missing, invalid, version, BOM`);
  }
}

if (matrix) {
  assert.deepEqual(await readHyphaMeasurePickerResult({ canceled: true }), { canceled: true });
  assert.deepEqual(await readHyphaMeasurePickerResult({
    canceled: false, filePaths: ['C:/KirinFixture/companion.csv'],
  }, { platform: 'win32', openFile: () => assert.fail('CSV must not be opened as a result') }), { error: 'no-response' });
  const begin = createLatestMeasureReceipt();
  const old = begin(() => true);
  const current = begin(() => true);
  assert.deepEqual(old.finish({ text: 'old' }), { superseded: true });
  assert.equal(current.finish({ text: 'current' }).text, 'current');
}
for (const [code, reason] of [
  ['EBUSY', matrix ? 'in-use' : 'temporarily-unavailable'],
  ['EACCES', matrix ? 'access-not-granted' : 'access-denied'],
  ['EIO', 'read-unavailable'],
]) {
  const openFile = async () => { throw Object.assign(new Error('test-only'), { code }); };
  const file = join(dir, 'test-unreadable.hyphameasure');
  assert.equal((await readHyphaMeasureLaunch(file, { platform: 'win32', openFile })).reason, reason);
  assert.deepEqual(await readHyphaMeasureLaunch(file, { platform: 'darwin', openFile }),
    { name: 'test-unreadable.hyphameasure', error: 'unreadable',
      ...(matrix && code === 'EACCES' ? { reason: 'access-not-granted' } : {}) });
}
console.log('all ' + (rows.length * measurements.length) + ' synthetic POST documents and platform controls passed; no native application launch');
}

import assert from 'node:assert/strict';
import { test } from 'node:test';
import { mkdtempSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { bundleRecord, VERSION } from './build-installer.mjs';

function fixture(context, role = 'PRE') {
  const root = mkdtempSync(join(tmpdir(), 'h-n1223-module-'));
  context.after(() => rmSync(root, { recursive: true, force: true }));
  const name = 'Kirin Hypha ' + role + '.vst3';
  const binary = join(root, name, 'Contents', 'x86_64-win', name);
  const meta = join(root, name, 'Contents', 'Resources', 'moduleinfo.json');
  for (const file of [binary,meta]) mkdirSync(dirname(file), { recursive:true });
  writeFileSync(binary,'place-holder VST3 fixture');
  return { record: text => { writeFileSync(meta,text); return bundleRecord(root,role); }, meta };
}
test('VST3 installer requires the actual top-level module version', t => {
 const f=fixture(t);
 assert.equal(f.record(JSON.stringify({Version:VERSION})).role,'PRE');
 assert.throws(()=>f.record('{"Version": "0.0.0", "Classes": [{"Version": "'+VERSION+'"}]}'),/does not declare version/);
 assert.throws(()=>f.record('{"Classes": [{"Version": "'+VERSION+'"}]}'),/does not declare version/);
});
test('normal JUCE trailing commas/CRLF are accepted without rewriting moduleinfo', t => {
 for(const role of ['PRE','POST']){
  const f=fixture(t,role);
  const official=readFileSync(new URL('./fixtures/juce-moduleinfo-'+role+'.json5',import.meta.url),'utf8');
  const text=official.replaceAll('1.1.51',VERSION).replace(/\r?\n/g,'\r\n');
  assert.equal(f.record(text).role,role);
  assert.equal(readFileSync(f.meta,'utf8'),text);
 }
});

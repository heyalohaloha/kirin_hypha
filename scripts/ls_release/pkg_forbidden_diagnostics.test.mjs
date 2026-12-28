import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { rejectU07qPayload, rejectKnownTrialBinary } from './pkg_forbidden_diagnostics.mjs';

test('production Mac PKG rejects nested qualification-only bridge and wrong variant', t => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-diagnostics-contract-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const contents = path.join(root, 'Library/Audio/Plug-Ins/VST3/Kirin Hypha POST.vst3/Contents');
  fs.mkdirSync(contents, { recursive: true });
  fs.writeFileSync(path.join(contents, 'Info.plist'), 'inert fixture');
  assert.doesNotThrow(() => rejectU07qPayload(root));
  const bridge = path.join(contents, 'libKirinU07QBridge.dylib');
  fs.writeFileSync(bridge, 'inert qualification fixture');
  assert.throws(() => rejectU07qPayload(root), /Qualification-only/);
  fs.rmSync(bridge);
  fs.mkdirSync(path.join(root, 'Kirin Hypha POST U07Q.aaxplugin'));
  assert.throws(() => rejectU07qPayload(root), /Qualification-only/);
});

import {TRIAL_COMMITS} from './release_source_identity.mjs';
test('qualification identity binary deny-only check sees bytes spanning read boundary',t=>{
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-trial-binary-'));t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
 const file=path.join(root,'fixture.bin');
 fs.writeFileSync(file,Buffer.alloc(65530,1));assert.doesNotThrow(()=>rejectKnownTrialBinary(file));
 fs.appendFileSync(file,TRIAL_COMMITS[0]);assert.throws(()=>rejectKnownTrialBinary(file),/Qualification-only/);
});

test('qualification APP_REF_TRIAL names are rejected before production packaging', t => {
  const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-manifest-'));
  t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
  fs.writeFileSync(path.join(root,'Kirin Hypha APP_REF_TRIAL.json'),'{}');
  assert.throws(()=>rejectU07qPayload(root), /Qualification-only/);
});

test('personal build paths in text metadata are rejected without echoing them', t => {
  const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-manifest-'));
  t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
  const file=path.join(root,'moduleinfo.json');
  fs.writeFileSync(file,JSON.stringify({path:'/Us'+'ers/Shared/Kirin'}));
  assert.doesNotThrow(()=>rejectU07qPayload(root));
  fs.writeFileSync(file,JSON.stringify({path:'/Us'+'ers/fixture/private/project'}));
  assert.throws(()=>rejectU07qPayload(root), e=>/Personal build path/.test(e.message) && !e.message.includes('fixture/private'));
  fs.writeFileSync(file,JSON.stringify({path:'C:\\Users\\fixture\\private'}));
  assert.throws(()=>rejectU07qPayload(root), /Personal build path/);
});

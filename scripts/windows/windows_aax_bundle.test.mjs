import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { inspectWindowsAaxRecord, loadWindowsAaxBundleManifest, recordAtBundle } from './windows-aax-bundles.mjs';

test('Windows AAX rejects an unreferenced qualification DLL even after staging', t => {
  const artifactRoot = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-aax-dll-'));
  t.after(() => fs.rmSync(artifactRoot, { recursive: true, force: true }));
  for (const source of loadWindowsAaxBundleManifest({ artifactRoot }).bundles) {
    const binary = path.join(source.bundle, source.binaryRelative);
    const pe = Buffer.alloc(256);
    pe.write('MZ');
    pe.writeUInt32LE(128, 0x3c);
    pe.write('PE\0\0', 128);
    pe.writeUInt16LE(0x8664, 132);
    fs.mkdirSync(path.dirname(binary), { recursive: true });
    fs.writeFileSync(binary, pe);
    fs.writeFileSync(path.join(path.dirname(binary), 'runtime.dll'), pe);
    const clean = inspectWindowsAaxRecord(source);
    const staged = recordAtBundle(source, path.join(artifactRoot, 'payload', source.name));
    fs.cpSync(source.bundle, staged.bundle, { recursive: true });
    for (const [record, relative, marker] of [
      [source, 'Contents/x64/KirinU07QBridge.dll', ''],
      [staged, 'Contents/Resources/sub/KIRINU07QBRIDGE.DlL', ''],
      [staged, 'renamed.dll', 'kirin_u07q_create'],
    ]) {
      const extra = path.join(record.bundle, relative);
      fs.mkdirSync(path.dirname(extra), { recursive: true });
      fs.writeFileSync(extra, Buffer.concat([pe, Buffer.from(marker)]));
      assert.throws(() => inspectWindowsAaxRecord(record), /U07Q/);
      fs.unlinkSync(extra);
      assert.equal(inspectWindowsAaxRecord(record).binarySha256, clean.binarySha256);
    }
  }
});

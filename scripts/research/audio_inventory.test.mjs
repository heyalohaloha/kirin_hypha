import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, mkdir, writeFile, symlink, rm, chmod, realpath } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { inventory } from './audio_inventory.mjs';

test('inventory reads only metadata and does not silently label files as independent songs', async () => {
  const root = await mkdtemp(path.join(os.tmpdir(), 'hypha-inventory-test-'));
  try {
    await writeFile(path.join(root, 'not actually audio.WAV'), '123');
    await writeFile(path.join(root, '._audio.wav'), 'resource fork');
    await mkdir(path.join(root, 'node_modules'));
    await writeFile(path.join(root, 'node_modules', 'ignored.wav'), 'x');
    await symlink(path.join(root, 'not actually audio.WAV'), path.join(root, 'link.wav'));
    const report = await inventory([root, root]);
    assert.equal(report.files, 1);
    assert.equal(report.bytes, 3);
    assert.equal(report.payload_read, false);
    assert.equal(report.entries[0].song_identity, null);
    assert.equal(report.entries[0].assignment, 'unassigned');
    assert.equal(report.by_extension['.wav'], 1);
    assert.deepEqual(report.failures, []);
  } finally { await rm(root, { recursive: true, force: true }); }
});

test('missing source root fails, not an empty successful corpus', async () => {
  await assert.rejects(inventory(['/a-nonexistent-hypha-research-input']));
});

// Windows and the root user can read a mode 000 folder, so there is nothing to observe there.
test('an unreadable folder is reported as a failure, not dropped',
  { skip: process.platform === 'win32' || process.getuid?.() === 0 }, async () => {
    const root = await realpath(await mkdtemp(path.join(os.tmpdir(), 'hypha-inventory-test-')));
    const locked = path.join(root, 'locked');
    try {
      await writeFile(path.join(root, '.hidden.flac'), '12');
      await mkdir(locked);
      await writeFile(path.join(locked, 'inside.wav'), 'x');
      await chmod(locked, 0o000);
      const report = await inventory([root]);
      assert.equal(report.files, 1);
      assert.deepEqual(report.failures, [{ path: locked, reason: 'directory_unreadable' }]);
    } finally {
      await chmod(locked, 0o700).catch(() => {});
      await rm(root, { recursive: true, force: true });
    }
  });

import { spawnSync } from 'node:child_process';
import { mkdtempSync, writeFileSync, rmSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import test from 'node:test';
import assert from 'node:assert/strict';

// None of these cases invokes real CTest, CMake, Cargo, the native-test runner, or any guard.
const checker = fileURLToPath(new URL('./check_native_shards.mjs', import.meta.url));
const invoke = (path) => spawnSync(process.execPath, [checker, '--build-dir', path, '--config',
    'Release', '--shards', '2', '--group', '^body$', ''], {
    encoding: 'utf8', env: { ...process.env, PATH: path },
});

test('missing CTest explains the invoking PATH and never emits a pass', () => {
    const path = mkdtempSync(join(tmpdir(), 'native-shards-no-tool-'));
    try {
        const result = invoke(path);
        assert.equal(result.status, 1);
        assert.match(result.stderr, /ctest is missing from PATH for native shard inventory/);
        assert.doesNotMatch(result.stdout, /PASS/);
    } finally { rmSync(path, {recursive: true, force: true}); }
});

test('tool exit failure is not described as missing tooling and never emits a pass', () => {
    const path = mkdtempSync(join(tmpdir(), 'native-shards-bad-tool-'));
    try {
        const safeFixture = join(path, 'ctest');
        writeFileSync(safeFixture, "#!/bin/sh\nprintf '%s\\n' 'test directory is not configured' >&2\nexit 7\n", {mode: 0o700});
        const result = invoke(path);
        assert.equal(result.status, 1);
        assert.match(result.stderr, /ctest -N failed: test directory is not configured/);
        assert.doesNotMatch(result.stderr, /missing from PATH/);
        assert.doesNotMatch(result.stdout, /PASS/);
    } finally { rmSync(path, {recursive: true, force: true}); }
});

test('malformed inventory is still an error even if the fixture exits zero', () => {
    const path = mkdtempSync(join(tmpdir(), 'native-shards-malformed-'));
    try {
        writeFileSync(join(path, 'ctest'), "#!/bin/sh\nprintf '%s\\n' '{\"kind\":\"wrong\",\"version\":{\"major\":1}}'\n", {mode: 0o700});
        const result = invoke(path);
        assert.equal(result.status, 1);
        assert.match(result.stderr, /unsupported CTest inventory/);
        assert.doesNotMatch(result.stdout, /PASS/);
    } finally { rmSync(path, {recursive: true, force: true}); }
});

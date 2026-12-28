import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

// A test file that no build file names never runs, and nobody notices.
const shell = fileURLToPath(new URL('../juce_shell/', import.meta.url));
const buildFiles = [join(shell, 'CMakeLists.txt'),
    ...readdirSync(join(shell, 'cmake')).filter((name) => name.endsWith('.cmake')).map((name) => join(shell, 'cmake', name)),
    join(shell, 'tools/app_compare_mac/HelperTarget.cmake')];

export function unnamed(sources, text) {
    const words = new Set(text.split(/[^A-Za-z0-9_]+/));
    return sources.filter((name) => ! words.has(name));
}

test('every isolated test file is named by a build file', () => {
    const sources = readdirSync(join(shell, 'tests/isolated')).filter((name) => name.endsWith('.cpp')).map((name) => name.slice(0, -4));
    assert.ok(sources.length > 100);
    assert.deepEqual(unnamed(sources, buildFiles.map((file) => readFileSync(file, 'utf8')).join('\n')), []);
});

test('a file that is only part of a longer name is reported', () => {
    assert.deepEqual(unnamed(['Alpha', 'AlphaBeta'], 'kirin_add(AlphaBeta)'), ['Alpha']);
});

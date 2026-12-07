import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const procedures = ['hypha_release_entry.md', 'aax_build_signing_entry.md'];
for (const name of procedures) {
  test(`L-054 serial build_only and AAX signing: ${name}`, () => {
    const text = readFileSync(new URL(`../docs/${name}`, import.meta.url), 'utf8');
    const rule = 'build_onlyとAAX署名は同時にdispatchせず、前のrunが終わってから次をdispatchする。';
    assert.ok(text.includes(rule));
    assert.doesNotMatch(text, /build_only[^。\n]*(?:AAX署名と並べてよい|同時にdispatchしてよい)/u);
  });
}

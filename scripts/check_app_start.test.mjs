import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const read = file => readFileSync(new URL('../juce_shell/' + file, import.meta.url), 'utf8');
const post = file => read('src/app_compare/' + file);
const helper = file => read('tools/app_compare_mac/' + file);

test('only the verified private child with independent responsibility may launch', () => {
  const launch = post('PostHelperMacLaunch.cpp');
  assert.match(launch, /responsibility_spawnattrs_setdisclaim[^;]+weak_import/);
  assert.match(launch, /inspectPostHelperMacBundle\(productVersion\)[\s\S]*POSIX_SPAWN_CLOEXEC_DEFAULT[\s\S]*responsibility_spawnattrs_setdisclaim == nullptr\s*\|\| responsibility_spawnattrs_setdisclaim\(&attributes.attrs, 1\) != 0\)\s*return \{Result::State::spawnFailed, admitted\};[\s\S]*::posix_spawn\(&pid, helperExecutable, &files.actions, &attributes.attrs,/);
  assert.equal(launch.match(/::posix_spawn\(/g).length, 1);
  assert.match(helper('AudioCaptureInfo.plist'), /NSAudioCaptureUsageDescription<\/key>\s*<string>[^<]+/);
});

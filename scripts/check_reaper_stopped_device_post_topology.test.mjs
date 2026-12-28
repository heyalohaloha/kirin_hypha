import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

test('REAPER stopped device observation verifies the same endpoint after topology', () => {
  const text = readFileSync(new URL('../juce_shell/src/live_compare/ReaperPdcAdapter.cpp', import.meta.url), 'utf8');
  const body = text.slice(text.indexOf('bool ReaperPdcAdapter::readStoppedDevice ('),
                          text.indexOf('void ReaperPdcAdapter::service ('));
  assert.match(body, /isThisTheMessageThread\(\)/);
  assert.match(body,/checkedRevision = revision;\s*checkedTopology = reaperStoppedTopology \(reinterpret_cast<std::uintptr_t> \(project\), revision\);/);
  const fence = body.slice(body.indexOf('checkedTopology = reaperStoppedTopology'));
  assert.match(fence,/if \(checkedTopology != 0\)[\s\S]*const auto revision = api.changes \(project\);\s*if \(revision != checkedRevision\)\s*return false;/);
  assert.match(body, /const auto sameMode = \[&\] \{ bool ok = false; return mode == read \("MODE", &ok\) && ok; \};/);
  for (const check of ['BSIZE', 'SRATE', 'IDENT_OUT', 'sameMode()', '!= project', '!= track', '!= take', '!= checkedRevision']) {
    assert.ok(fence.includes(check));
    assert.ok(fence.indexOf(check) < fence.indexOf('identity = checkedIdentity;'));
  }
  assert.match(fence, /if \(! checkedIdentity\) return false;[\s\S]*route = checkedRoute;\s*topology = checkedTopology;/);
});

test('REAPER single output rechecks the route before reusing a serial chain', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/live_compare/' + file, import.meta.url), 'utf8');
  const adapter = read('ReaperPdcAdapter.cpp');
  const body = adapter.slice(adapter.indexOf('bool ReaperPdcAdapter::soleWayOut'), adapter.indexOf('void ReaperPdcAdapter::service ('));
  assert.match(body, /impl->chain\.check[\s\S]*api\.changes \(project\) == revision[\s\S]*getReaperParent \(3\) == project[\s\S]*getReaperParent \(1\) == track[\s\S]*! host->getReaperParent \(2\)/);
  const code = read('ReaperSoleWayOut.h').split('struct ReaperSoleWayCache')[1];
  assert.match(code, /! api\.named[\s\S]*! api\.count[\s\S]*api\.count \(track\)[\s\S]*reaperChainKeepsSound/);
  assert.match(code, /reaperOnlyMainSend[\s\S]*reaperChainKeepsSound[\s\S]*reaperOnlyMainSend[\s\S]*! sameRoute\(\)[\s\S]*return serial;/);
});

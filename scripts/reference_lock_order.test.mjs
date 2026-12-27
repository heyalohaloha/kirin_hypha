import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';

const root = new URL('../juce_shell/src/', import.meta.url);
const read = name => fs.readFileSync(new URL(name, root), 'utf8');
const body = (text, head) => {
  const start = text.indexOf(head);
  assert.notEqual(start, -1, head);
  return text.slice(start, text.indexOf('\n}\n', start));
};

// handleLock's owner enters the Reference (a prepare returns it to A). The Reference calls back while it
// holds its own locks. So no answer to it may take handleLock.
test('what the Reference asks its processor never takes handleLock', () => {
  const reference = read('PluginProcessorReference.cpp');
  const made = body(reference, '::createReferenceAuditionController()');
  assert.doesNotMatch(made, /handleLock/);
  assert.match(made, /setReferenceAuditionGate \(active\)[\s\S]*setVersionBlindExclusion \(active\)/);
  const engine = read('PluginProcessorLifecycle.cpp');
  for (const head of ['::setReferenceAuditionGate (bool active)', '::setVersionBlindExclusion (bool active)']) {
    assert.match(body(engine, head), /ScopedLock engine \(engineSwapLock\)/);
    assert.doesNotMatch(body(engine, head), /handleLock\)/);
  }
  const recording = body(read('PluginProcessor.cpp'), '::isRecording() const');
  assert.match(recording, /engineSwapLock/);
  assert.doesNotMatch(recording, /handleLock/);
  assert.doesNotMatch(body(read('PluginProcessorOutputOwnership.cpp'), '::externalOutputStates() const'), /handleLock/);
});

test('the engine pointer changes only under the lock those answers take', () => {
  const files = fs.readdirSync(root).filter(name => /^PluginProcessor.*\.(cpp|h)$|^Processor.*\.h$/.test(name));
  const writes = files.flatMap(name => [...read(name).matchAll(/^.*(?:\bhyphaHandle = (?!=)|exchange \(hyphaHandle|replace \(hyphaHandle\)).*$/gm)]
    .map(found => `${name}: ${found[0].trim()}`));
  assert.deepEqual(writes.map(line => line.split(':')[0]).sort(),
    ['PluginProcessor.h', 'PluginProcessorFormat.cpp', 'PluginProcessorLifecycle.cpp']);
  assert.match(read('PluginProcessorFormat.cpp'), /ScopedLock swap \(engineSwapLock\);\s*staged->engines\.replace \(hyphaHandle\)/);
  assert.match(read('PluginProcessorLifecycle.cpp'), /ScopedLock swap \(engineSwapLock\);\s*return std::exchange \(hyphaHandle, next\)/);
});

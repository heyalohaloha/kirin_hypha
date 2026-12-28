import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const src = fs.readFileSync(new URL('../juce_shell/src/signal/ProductAdmissionDiag.cpp', import.meta.url),'utf8');
test('diagnostic uses the same Cubase resolver as the passive probe, not arbitrary prefixes', () => {
 const fn=src.slice(src.indexOf('const auto side ='),src.indexOf('const auto ver ='));
 assert.match(fn,/cubaseVst3DeviceBufferNotice \(id->host.wrapper, id->host.executable\)/);
 assert.doesNotMatch(fn,/startsWith \("cubase"\)/);
});

// VU: the printed numbers are held to about 3 Hz; the needles keep reading the live frame.
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { test } from 'node:test';

const src = new URL('../juce_shell/src/', import.meta.url);
const read = name => readFileSync(new URL(name, src), 'utf8');
const painter = read('HyphaHybridVuPainter.cpp');

test('the True Peak emphasis colour follows the same held value as the printed number', () => {
    assert.match(painter, /const auto truePeak = state\.currentAvailable \? numbers\.true_peak/);
    assert.match(painter, /std::isfinite \(truePeak\) && truePeak > truePeakEmphasisThresholdDbtp/);
    assert.doesNotMatch(painter, /state\.meter\.true_peak\s*>/);
});

test('held numbers never feed the needles: only the printed metrics and their layer cache read them', () => {
    const readers = readdirSync(src, { recursive: true })
        .filter(name => /\.(h|cpp)$/.test(name) && /held(Watch)?Numbers/.test(read(name))).sort();
    assert.deepEqual(readers, ['HyphaHybridVuPainter.cpp', 'HyphaHybridVuPainter.h',
        'HyphaObservatoryVu.cpp', 'HyphaVuLayerCache.h']);
    assert.equal(painter.match(/state\.heldNumbers/g).length, 2);
    assert.equal(painter.match(/state\.heldWatchNumbers/g).length, 2);
    // The state the needles are painted from still carries the live meter and watch values.
    assert.match(read('HyphaObservatoryVu.cpp'), /role, observatoryFrame\.meter, watchDisplay,/);
});

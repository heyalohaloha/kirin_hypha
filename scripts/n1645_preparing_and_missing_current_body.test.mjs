import assert from 'node:assert/strict';
import fs from 'node:fs';
import { test } from 'node:test';
const src = name => fs.readFileSync(new URL('../juce_shell/src/measure/' + name, import.meta.url), 'utf8');
test('the ordinary name and floor share the current accepted run; preparation can still show ETA without old detail', () => {
    const p = src('AutoInventoryPainter.cpp');
    assert.match(p, /const bool itemBody = running && heading == AutoHeading::ordinary\s*&& \(a\.stage == SessionStage::measuring \|\| a\.stage == SessionStage::refining\s*\|\| a\.stage == SessionStage::history\);/);
    assert.match(p, /current = view\.currentAutoItem\.visibleDuringBody \(itemBody, a\.run\)/);
    assert.match(p, /terrainCue \(itemBody, current\)/);
    assert.match(p, /timing = auto_narrow::timing \(running, eta, a\.measured, view\.autoPlanMinutes\)/);
    assert.match(src('AutoCurrentItemViewPoll.h'), /visibleDuringBody \(bool ordinaryBody, std::uint64_t run\) const noexcept\s*\{ return ordinaryBody \? visibleFor \(run\) : std::nullopt; \}/);
});

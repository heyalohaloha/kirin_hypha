import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const load = file => readFileSync(new URL('../juce_shell/src/measure/' + file, import.meta.url), 'utf8');
test('static comparison uses the measured PRE dBFS basis, never substitutes commanded stimulus for absent input', () => {
    const compare = load('AutoRunComparison.h');
    assert.match(compare, /std::tie \(recipe,focus,repeats,channel,category,unit,hz,level,frames,waveform,measuredPreDbfs\)/);
    assert.match(compare, /key\.recipe == 12 && ! key\.measuredPreDbfs/);
    assert.match(compare, /! k\.measuredPreDbfs \|\| std::isfinite \(\*k\.measuredPreDbfs\)/);
    assert.match(load('AutoRunComparisonAdapter.h'), /s\.recipeCode == 12 && p\.measuredInput && std::isfinite \(\*p\.measuredInput\)/);
    assert.match(load('AutoComparisonEditor.h'), /r\.key\.measuredPreDbfs\.value_or \(r\.key\.level\)/);
});

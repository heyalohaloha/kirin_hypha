import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const s = readFileSync(new URL('../juce_shell/src/PluginEditorLiveCompare.cpp', import.meta.url), 'utf8');
test('a stable report sampled while the ordinary count/run changes is not the footer of the new run', () => {
  assert.match(s, /observedTransport = hypha::live_compare_ui::observeComparisonTransport \(processorRef\);\s*const auto current = processorRef\.liveCompareStatus\(\);/);
  assert.match(s, /sameViewRun = openingRun == processorRef\.liveComparePlaybackRun\(\)\s*&& current\.sessionGeneration == status\.sessionGeneration/);
  assert.match(s, /transport = sameViewRun \? observedTransport : hypha::live_compare_ui::DisplayTransport::unknown;\s*const auto transportCopy/);
  assert.match(s, /transport, sameViewRun && current\.active && ! current\.finishing/);
});

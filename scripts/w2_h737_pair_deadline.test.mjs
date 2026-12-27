import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const p=fs.readFileSync('juce_shell/tests/automatic_pair_product_test.cpp','utf8');
test('five seconds measures actual eligible release, preserving recording constraint',()=>{
 assert.match(p,/test_pair_deadline::expired\(released, now, found, releasedAt\)/);
 assert.match(p,/if \(! released\)[\s\S]+setRecording \(false\)[\s\S]+releasedAt = now/);
 const h=fs.readFileSync('juce_shell/tests/AutomaticPairFixtureDeadline.h','utf8');
 assert.match(h,/now - \(released \? releasedAt : opened\) > std::chrono::seconds\(5\)/);
});

import assert from 'node:assert/strict';
import fs from 'node:fs';
import {test} from 'node:test';
const x = fs.readFileSync(new URL('../juce_shell/src/HyphaUnconfirmedTransportNotice.h', import.meta.url), 'utf8');
test('stopped, unknown, and resumed UI inspect the old and new freshness without inferring playback from the callback', () => {
    assert.match(x, /const auto before = p\.hostTransportReport\(\);\s*const bool freshBefore = p\.heartbeatLive\(\);\s*const auto after = p\.hostTransportReport\(\);\s*const bool freshAfter = p\.heartbeatLive\(\);/);
    assert.match(x, /return transportFromObserved \(offlineBefore, offlineAfter, freshBefore, freshAfter, before, after\);/);
    assert.match(x, /if \(! freshBefore \|\| ! freshAfter \|\| before != after\) return DisplayTransport::unknown/);
});

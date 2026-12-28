import assert from 'node:assert/strict';
import fs from 'node:fs';
import {test} from 'node:test';
const source = name => fs.readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');
test('fresh transport alone does not let an old signal reason cover current timing preparation', () => {
    const ui = source('PluginEditorFeedback.cpp');
    assert.match(ui, /timingPreparing = beforeStatus\.timingReentryPending \|\| latest\.timingReentryPending/);
    assert.match(ui, /namedMatchToastView \(namedMatchToastScope, visible, latest\.sessionGeneration, before, after, transport, timingPreparing\)/);
    assert.match(source('HyphaNamedMatchToastScope.h'), /\|\| timingPreparing\) return NamedMatchToastView::retire;/);
});

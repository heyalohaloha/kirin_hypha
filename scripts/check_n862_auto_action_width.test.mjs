import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const r=s=>readFileSync(new URL('../juce_shell/src/'+s,import.meta.url),'utf8');
test('the visible next action is preferred to generic state if only the prefix overflows',()=>{
    const inv=r('measure/AutoInventoryPainter.cpp').split('const auto next =')[1].split('if (layout.compactInventory)')[0];
    assert.match(inv,/prefix \+ action/);
    const full=inv.indexOf('shownWidth (font, text) <= available.getWidth()) return text;');
    const action=inv.indexOf('shownWidth (font, action) <= available.getWidth()) return action;');
    assert.ok(full>=0 && action>full);
    assert.ok(inv.indexOf('Next run is blocked')>action);
});
test('the full localized reason remains attached to the original action',()=>{
    const src=r('measure/MeasurePlanControlsLayout.h');
    assert.match(src,/runAuto\.setDescription \(accessibleReason\);\s*runAuto\.setTooltip \(accessibleReason\);/);
    assert.match(src,/i18n::tr \(measure_face::MeasureLayout::blockText \(copyCode\)\)/);
});

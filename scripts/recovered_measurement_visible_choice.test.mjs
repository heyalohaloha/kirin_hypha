import assert from 'node:assert/strict';
import fs from 'node:fs';
import {test} from 'node:test';
const source = name => fs.readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');

test('explicit older-copy choice marks only the matching rendered receipt, not an older visible card', () => {
    const service = source('MeasureBackupEditorService.h');
    const choice = service.slice(service.indexOf('void KirinHyphaEditor::showPreviousAutoCopy'), service.indexOf('void KirinHyphaEditor::presentHistoricalCopy'));
    assert.match(choice, /sameHistoricalCopyOffer \(offered, previousAutoCopyOffer\(\)\)/);
    assert.match(choice, /matchingHistoricalCopyVisible \(offered\)[\s\S]*?measureBackupHistoricalExplicit = true/);
    assert.match(choice, /presentHistoricalCopy \(true\)/);
});
test('an older receipt loses the rendered slot on replacement; it cannot overwrite a normal Save surface', () => {
    const service = source('MeasureBackupEditorService.h');
    const refresh = service.slice(service.indexOf('void KirinHyphaEditor::updateHistoricalBackupNotice'), service.indexOf('void KirinHyphaEditor::hideHistoricalCopyView'));
    assert.match(refresh, /! mayKeepHistoricalCopyNotice \(scope\)[\s\S]*?return;[^\n]*chosen copy remains available/);
    assert.match(refresh, /measureBackupHistoricalNotice\.isVisible\(\)\s*&& ! matchingHistoricalCopyVisible \(offer\)[\s\S]*?clear\(\);[\s\S]*?measureBackupHistoricalDisplayed = 0;[\s\S]*?measureBackupHistoricalExplicit = false/);
    assert.match(service, /measureBackupHistoricalDisplayed = saved\.choice;/);
    assert.ok(refresh.indexOf("! matchingHistoricalCopyVisible (offer)") < refresh.indexOf("! mayKeepHistoricalCopyNotice (scope)"));
});
test('readback dispatch remains separate from the normal Save, and an old visible receipt is not handed off', () => {
    const service = source('MeasureBackupEditorService.h');
    assert.match(service, /! mayKeepHistoricalCopyNotice \(scope\) \|\| ! matchingHistoricalCopyVisible \(offer\)\) return;[\s\S]*?launchSavedFile \(file\.getFullPathName\(\)/);
    assert.match(service, /measureBackupHistoricalNotice\.complete \(ticket, accepted\)/);
    const routes = source('PluginEditorOperations.cpp');
    assert.match(routes, /chooseMeasureResultFile \(saveResult\)/);
    assert.match(routes, /showPreviousAutoCopy \(std::get<2> \(abOffer\)\)/);
});

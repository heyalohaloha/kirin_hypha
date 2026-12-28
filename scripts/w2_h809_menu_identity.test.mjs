import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('replacement menu intent cannot change a different selected PID; END still returns A',()=>{
 const h=src('app_compare/PostAppInPlaceMatch.h');
 assert.match(h,/if \(item == 2\) return CompareMenuAction::end;[\s\S]*if \(item == 1\) return current\.selectedPid == shownPid\s*\? CompareMenuAction::chooseDifferent : CompareMenuAction::none;/);
});
test('replacement cancel has no change commit and stale identity cannot commit',()=>{
 const w=src('app_compare/PostAppWinProductOwner.h');
 assert.match(w,/! preview->offer\.matches \(currentReplacement\(\)\)[\s\S]*preview\.reset\(\);\s*return;/);
 assert.match(w,/if \(! row\) return rejectReplacement \(Reason::none\);[\s\S]*if \(! winCurrentSource \(preview->rows\[\*row\]\)\) return listReplacementAgainAfterDeparture\(\);/);
 const p=src('PluginProcessorPostApp.cpp');
 assert.match(p,/return postAppPort->previewReplacement\(\);/);
 assert.match(p,/keepsComparisonDuringMacChoice \(before\)\)\s*return result;/);
});

import { test } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const root=process.argv[2] || process.cwd();
const read=(p)=>fs.readFileSync(root+'/juce_shell/src/'+p,'utf8');
const menu=()=>read('HyphaReferenceAppEntryMenu.h');
const app=()=>read('HyphaReferenceAppEntry.h');
const sel=()=>read('HyphaReferenceSelection.cpp');
const ctrl=()=>read('HyphaReferenceSelectionControl.h');
const inventory=()=>read('measure/ResultInventorySurface.h');
test('APP first choice has translated AX title and action description',()=>{
 assert.match(menu(),/chooseApp\.setTitle \(i18n::tr \("Choose an app"\)\)/);
 assert.match(menu(),/chooseApp\.setDescription \(i18n::tr \("Select an app\."\)\)/);
});
test('APP compare menu refusal spoken consistently',()=> {
 assert.match(app(),/more\.setDescription \(more\.getTooltip\(\)\)/);
 assert.match(app(),/daw\.setDescription \(dawDetail\)/);
});
test('Version recovery speaks actual stage and same choice action',()=> {
 assert.match(sel(),/if \(&box == &versionBox\)[\s\S]*i18n::tr \(stepText \(current\.versionStep\)\)/);
 assert.match(sel(),/Select the current Version again to reconnect\./);
 assert.match(sel(),/label\.setDescription \(box\.getDescription\(\)\)/);
});
test('Version keyboard picker chooses enabled highlighted item; cancellation unchanged',()=> {
 assert.match(ctrl(),/isItemEnabled \(getSelectedId\(\)\)/);
 assert.match(ctrl(),/withInitiallySelectedItem \(initial\)/);
 assert.match(ctrl(),/if \(id <= 0\)[\s\S]*safe->grabKeyboardFocus\(\);[\s\S]*return;/);
 assert.match(ctrl(),/chooseRow \(key\)/);
 assert.match(ctrl(),/else if \(onChange\) onChange\(\)/);
});
test('AUTO row state has non-blank fallback, no fake reading',()=> {
 assert.match(inventory(),/row->state\.trim\(\)/);
 assert.match(inventory(),/state\.isEmpty\(\) \|\| state == "-"[\s\S]*No measured value/);
 assert.match(inventory(),/row->reading\.isEmpty\(\)[\s\S]*automatic\.lookup \(row->origin\)/);
});
test('AUTO page change updates accessible state without selecting result',()=> {
 assert.match(inventory(),/const bool changedPage/);
 assert.match(inventory(),/if \(changedPage && count > 0\)[\s\S]*titleChanged[\s\S]*valueChanged/);
 assert.match(inventory(),/selected && keyboard[\s\S]*measureSignal\.grabKeyboardFocus/);
 assert.match(inventory(),/owner\.selectResult \(row->origin\); \/\/ UI selection only, never Start/);
});
test('currently measuring row is accessible from exact active item, not stale result or timer',()=>{
 const s=inventory();
 assert.match(s,/auto currentItemName\(\) const/);
 assert.match(s,/currentAutoItem\.visibleDuringBody \(itemBody, a.run\)/);
 assert.match(s,/! view.autoBodyIncomplete && view.nextStartReason.isEmpty\(\)/);
 assert.match(s,/a.stage == SessionStage::measuring[\s\S]*SessionStage::history/);
 assert.match(s,/setWantsKeyboardFocus \(count > 0 \|\| currentItemName\(\).isNotEmpty\(\)\)/);
 assert.match(s,/Currently measuring:/);
 assert.match(s,/Use Up and Down\. This row is read-only\./);
});

test('APP focus returns only to shown enabled control in same focused editor',()=>{
 const s=menu();
 assert.match(s,/wasFocused && ! showChoice && getPeer\(\) && getPeer\(\)->isFocused/);
 assert.match(s,/getCurrentlyFocusedComponent\(\) == nullptr/);
 assert.match(s,/target->isShowing\(\) && target->isEnabled\(\)[\s\S]*target->grabKeyboardFocus/);
});
test('current row eligibility updates with actual current item without increasing screen-reader announcements',()=>{
 const s=read('measure/MeasureCurrentAutoItemView.h');
 assert.match(s,/shown\.replace \(visible, current.run, generation, update\)\) \{ resultSurface.updateKeyboardSurface\(\);/);
 assert.equal((s.match(/postAnnouncement \(/g)||[]).length,1);
 assert.match(s,/currentItemSpeech.select/);
});
test('JA EN key guidance identifies keyboard navigation and no result-row start',()=>{
 const en=fs.readFileSync(root+'/docs/manual/screen_and_keys.md','utf8');
 const ja=fs.readFileSync(root+'/docs/manual/screen_and_keys.ja.md','utf8');
 assert.match(en,/AUTO result inventory[\s\S]*neither it nor a result row starts a test/);
 assert.match(en,/currently selected Version again is an explicit request to reconnect/);
 assert.match(ja,/現在の測定項目名は閲覧のみで、結果行からも新しい測定は始まりません/);
 assert.match(ja,/現在のVersionを再選択すると再接続を要求します/);
});

test('readonly current and result rows never claim an actionable AX button',()=>{
 const s=inventory();
 assert.match(s,/c.rowActionable\(\) \? juce::AccessibilityRole::button[\s\S]*: juce::AccessibilityRole::staticText/);
 assert.match(s,/if \(rowActionable\(\)\)[\s\S]*actions.addAction/);
 assert.match(s,/lastActionable != actionable[\s\S]*invalidateAccessibilityHandler/);
});

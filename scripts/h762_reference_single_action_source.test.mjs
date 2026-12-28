import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=process.env.H762_SOURCE || path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const read=n=>fs.readFileSync(path.join(root,'juce_shell/src',n),'utf8');
test('level unavailable names exactly the specific action instead of appending SELECT AGAIN',()=>{
 const h=read('HyphaReferencePendingUI.h');
 assert.match(h,/case Stage::sourceLevelUnavailable: return "PREPARE SOURCE LEVEL IN KIRIN OS"/);
 assert.match(h,/const bool levelMissing = pending.stage == Stage::sourceLevelUnavailable/);
 assert.match(h,/state.pendingAudition.waiting\(\) \|\| levelMissing \? "" : " \/ SELECT AGAIN"/);
});
test('B-file guide reuses the existing full localized stop sentence and preserves the exact C sentence',()=>{
 const g=read('HyphaReferenceGuide.cpp').split('if (state.pendingAudition.stage !=')[1];
 assert.match(g,/result.detail = stoppedCheck;/);
 assert.match(g,/referenceStoppedFileLine \(pending.slot == 3/);
 assert.match(g,/result.detail = juce::String \(stoppedB\) \+ "\\nA stays live\."/);
 assert.match(read('HyphaJapaneseReference.cpp'),/"A stays live\.", u8"音はAのままです。"/);
 assert.ok(g.indexOf('stoppedB')<g.indexOf('A stays live. Choose the source again.'));
});
test('an urgent comparison action preserves the target failure fact, not a second retry',()=>{
 const h=read('HyphaReferenceStatusRow.cpp');
 assert.match(h,/comparisonActionFirst = !idle/);
 assert.match(h,/retry && !comparisonActionFirst/);
 assert.match(h,/if \(comparisonActionFirst && current.targets.showingQueue\)\s*notice = juce::String \(current.targets.waiting\) \+ " QUEUED";/);
 assert.match(h,/else line.text \+= " \/ " \+ notice;/);
 const service=read('reference_audition/ReferenceTargetService.h');
 assert.match(service,/result.showingQueue = ! result.measuring && result.waiting > 0 && result.issue.isEmpty\(\)/);
 assert.match(service,/if \(result.showingQueue\)\s*result.issue = juce::String \(result.waiting\) \+ " QUEUED \/ REMOVE A TARGET TO CONTINUE";/);
 assert.doesNotMatch(h + service, /NOT ADDED:|REMOVE ONE TO MAKE ROOM/);
 assert.match(h,/line.text = notice \+ " \/ " \+ line.text/);
});
test('painted status and guide use the same full sentence for accessibility, hidden blind stays empty',()=>{
 const h=read('HyphaReferenceComponent.cpp');
 assert.match(h,/const auto full = statusLineWhole\(\)/);
 assert.match(h,/!statusRowConcealed\(\) && statusLineShown\(\) && statusStrip.isVisible\(\)/);
 assert.match(h,/full.isNotEmpty\(\) \? full : statusTextLayout \(row\).line.text/);
 assert.match(h,/statusStrip.setDescription \(spoken\)/);
 assert.match(h,/!blindSession && guideShown \? guide \(current\)/);
 assert.match(h,/i18n::tr \(shownGuide.heading\) \+ "\\n" \+ i18n::tr \(shownGuide.detail\)/);
});

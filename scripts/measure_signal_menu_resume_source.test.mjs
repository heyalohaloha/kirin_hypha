import test from 'node:test'
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'

const source = path => readFileSync(new URL('../juce_shell/src/' + path, import.meta.url), 'utf8')
test('menu from LEVEL opens setup only; it never presses or restores a previous generation', () => {
  const menu = source('PluginEditorOperations.cpp')
  const handler = menu.split('if (result == openSignalSetupAction)')[1].split('if (result == compareQuickGuideAction)')[0]
  assert.match(handler, /informationBlockedByBlind/)
  assert.match(handler, /requestObservatoryDomain .*Domain::measure/)
  assert.match(handler, /measurePanelVisible/)
  assert.match(handler, /restoreMeasureMode \(2u\)/)
  assert.doesNotMatch(handler, /requestSignal|userAction|signalStartAction|handleSignalUserAction/)
  assert.match(menu, /measureResponsePresented[\s\S]*?canRequestProductStart/)
  assert.match(source('PluginProcessorService.cpp'), /if \(! signalUserCanStart\(\)/)
  assert.match(source('signal/ProductEndpoint.cpp'), /controlReady\(\)[\s\S]{0,120}status \(s\) && s\.ready/)
})

test('hidden editor returns before visible measure updates; restoral tick and file completion stay independent',()=>{
 const sourceText=source('PluginEditorLifecycle.cpp');
 const start=sourceText.indexOf('void KirinHyphaEditor::timerCallback()');
 const hidden=sourceText.indexOf('    if (!showing)',start);
 const presentation=sourceText.indexOf('    const bool measureShown',hidden);
 assert.ok(start>=0 && hidden>start && presentation>hidden);
 assert.ok(sourceText.indexOf('refreshSpaceVisibility();',start)<hidden);
 assert.ok(sourceText.indexOf('serviceMeasureFileWrite();',start)<hidden);
 const block=sourceText.slice(hidden,presentation);
 assert.match(block,/setReferenceViewPresented \(false, this\)/);
 assert.match(block,/vuLive\(\).setEnabled \(false\)/);
 assert.match(block,/dropWaitingRequests\(\)/);
 assert.match(block,/\breturn;/);
 assert.match(source('EditorPresentationPoll.h'),/showing \|\| visibleMs >= 80 \? visibleMs : 80/);
});

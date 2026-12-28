import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const source = x => fs.readFileSync(new URL('../juce_shell/src/' + x, import.meta.url), 'utf8')
test('v62 painter preserves compact reason and existing ETA before the optional current item', () => {
 const x = source('measure/AutoInventoryPainter.cpp')
 assert.match(x, /currentAutoItem\.visibleDuringBody \(itemBody, a.run\)/)
 assert.match(x, /: preferCurrentAutoSummary \(heading\) \? status : blocked.isNotEmpty\(\) \? blocked\s*: preserveWithItem \(top, 12, estimateIfFits/)
 assert.match(x, /estimateIfFits \(timingBox, float \(14 \+ up\), status\)/)
 assert.match(x, /if \(heading == AutoHeading::gaps\)[\s\S]*?else if \(item.isNotEmpty\(\)\)/)
})
test('late previous backup has its own component and cannot replace the current Save notice', () => {
 const x = source('MeasureBackupEditorService.h')
 assert.match(x, /selected != juce::File \{\} && selected == done->destination/)
 assert.match(x, /measureBackupHistoricalNotice\.showForWrite/)
 assert.match(x, /measureBackupHistoricalNotice\.complete/)
 assert.doesNotMatch(x, /measureSavedNotice\.(showForWrite|clear)|autoEta\.observe|requestProductStart/)
 assert.match(x, /canPresentPreviousBackup \(historicalBackupScopeCurrent\(\)\)/)
 assert.match(source('HyphaMeasureOpen.h'), /previous-auto-open-in-kirin-os/)
})

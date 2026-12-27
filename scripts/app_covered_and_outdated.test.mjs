import test from 'node:test'
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
const read = p => readFileSync(new URL(`../juce_shell/src/${p}`, import.meta.url), 'utf8')

test('a REFERENCE covered by APP takes no keys, drops or read-out', () => {
  assert.match(read('PluginEditorShortcuts.cpp'), /Domain::reference && referenceView\.referenceInputPresented\(\)/)
  const start = read('PluginEditorShortcutDispatch.cpp').split('case Command::startBlind:')[1].split('case Command::blindSourceOne:')[0]
  assert.match(start, /Domain::reference && ! referenceView\.referenceInputPresented\(\)/)
  assert.match(start, /reasonAt \(&referenceView\.footerStatusStrip\(\)\)[\s\S]*else requestBlindStart\(\)/)
  const editor = read('PluginEditorReference.cpp') + read('PluginEditorReferenceEntry.cpp')
  // 灰色にする時は理由も持たせる（unavailable::set が setEnabled を呼ぶ）。
  assert.match(editor, /unavailable::set \(strip, ! body\.isEmpty\(\), "End the APP comparison to use Reference\."\)/)
  assert.match(editor, /part->setAccessible \(! body\.isEmpty\(\)\)/)
})

test('the V shortcut reveals DETAILS and respects the current Blind control and separate approval', () => {
  const request = read('HyphaReferenceNavigation.cpp').split('Component::requestVersionBlind()')[1].split('Component::stepSong')[0]
  assert.match(request, /versionPage\(\) && ! blindButton\.isVisible\(\) && ! versionDetailsOpen/)
  assert.match(request, /current\.versionId\.isNotEmpty\(\) && current\.libraryReceived && current\.osAccess != os_access::State::unowned/)
  const gates = ['! referenceInputPresented()', '! pageCurrent (current.comparisonSlot)', 'detailsButton.onClick()',
    'if (! blindButton.isVisible())', 'if (! blindButton.isEnabled())', 'unavailable::reasonAt (&blindButton)', 'onStartBlind()']
  let at = -1
  for (const gate of gates) {
    const position = request.indexOf(gate)
    assert.ok(position > at, gate)
    at = position
  }
  assert.equal(request.match(/onStartBlind\(\)/g)?.length, 1)
  assert.doesNotMatch(request, /onAction|actionButton\.onClick|approveBlindLowerA/)
})

test('a silent helper is asked to leave after two seconds and killed two seconds later', () => {
  assert.match(read('app_compare/PostHelperAliveWatch.h'), /gapLimit = std::chrono::seconds \(2\)/)
  assert.match(read('app_compare/PostHelperMacLaunch.cpp'), /closedAtMs >= 2000\)/)
  assert.match(read('app_compare/PostHelperMacService.cpp'), /std::chrono::seconds \(3\)/)
})

test('an outdated helper is named to the user in both languages', () => {
  const text = 'Reopen the DAW. If this stays, install Hypha again.'
  assert.ok(read('HyphaReferenceAppEntry.h').includes(text))
  assert.ok(read('HyphaJapaneseReference.cpp').includes(text))
  assert.match(read('app_compare/PostHelperMacWorkerSession.h'), /outdatedHelper \(channel\.bundle\)/)
})

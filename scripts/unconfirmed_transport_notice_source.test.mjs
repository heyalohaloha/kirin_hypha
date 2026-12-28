import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const source = name => fs.readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8')
test('ordinary LISTEN text, footer and menu use only the display report policy', () => {
  const policy = source('HyphaUnconfirmedTransportNotice.h')
  assert.doesNotMatch(policy, /isPlaying\(|getPlayHead|prepareToPlay|StartResult/)
  const named = source('PluginEditorLiveCompare.cpp')
  assert.match(named, /observedTransport = hypha::live_compare_ui::observeComparisonTransport \(processorRef\)/)
  assert.match(named, /comparisonTransportCopy \(\s*presentation\.action == hypha::live_compare_ui::RecoveryAction::play, transport\)/)
  assert.match(source('PluginEditorLiveBlind.cpp'), /RecoveryAction::play,\s*hypha::live_compare_ui::observeComparisonTransport \(processorRef\)/)
  assert.match(source('PluginEditorLiveCompare.cpp'), /footer\.recoveryHelp = transportCopy\.title \? transportCopy\.title/)
})
test('every new comparison report and next-step label exists in Japanese', () => {
  const policy = source('HyphaUnconfirmedTransportNotice.h')
  const japanese = source('HyphaJapaneseBlind.cpp')
  for (const [, title, next] of policy.matchAll(/return \{ "([^"]+)", "([^"]+)" \};/g)) {
    assert.ok(japanese.includes('"' + title + '"'))
    assert.ok(japanese.includes('"' + next + '"'))
  }
})

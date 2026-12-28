import test from 'node:test'
import assert from 'node:assert/strict'
import fs from 'node:fs'
const read = name => fs.readFileSync(new URL(`../juce_shell/${name}`, import.meta.url), 'utf8')
test('lra-preparing product state expression, translation key and normal colour change together', () => {
  const metrics = read('src/HyphaObservatoryMetrics.cpp') + read('src/HyphaObservatoryMetricPanel.h')
  assert.match(metrics, /warmingLra \(observatoryFrame\)/)
  assert.match(metrics, /waiting = textOverride\.endsWith \(" s left"\)/)
  assert.match(metrics, /waiting \? COL_OBSERVATORY_VALUE/)
  assert.match(read('src/HyphaJapaneseObservatory.cpp'), /\{ "%1 s left", u8"あと %1 秒" \}/)
  assert.doesNotMatch(metrics, /"WARMING "/)
})
test('bounce-notice complete requested sentences share the existing readable wrapping contract', () => {
  const english = 'Before a realtime bounce, press END and wait for the level to return'
  const japanese = 'リアルタイム書き出しは、比較を終了し音量の復帰後に'
  assert.ok(read('src/HyphaComparisonNotices.h').includes(`beforeRealtimeBounce = "${english}"`))
  assert.ok(read('src/HyphaJapaneseNotices.cpp').includes(`{ "${english}", u8"${japanese}" }`))
  assert.match(read('src/HyphaFooterNoticeFont.h'), /text == comparison_ui::beforeRealtimeBounce/)
})

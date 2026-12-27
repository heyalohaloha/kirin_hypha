import assert from 'node:assert/strict'
import fs from 'node:fs'
import { test } from 'node:test'

const read = path => fs.readFileSync(new URL('../' + path, import.meta.url), 'utf8')
const ffi = 'crates/kirin_hypha_ffi/src/'
const signal = 'juce_shell/src/signal/'
const strip = source => source.replace(/^\s*\/\/\/.*$/gm, '')
const names = body => strip(body).split(',').map(item => item.trim()).filter(Boolean)

test('ordinary editor table includes all Rust families plus four dynamic cells', () => {
  const family = read('crates/kirin_measure/src/measure_auto_family.rs')
  const ui = read('juce_shell/src/measure/AutoCurrentItemText.h')
  assert.deepEqual(names(ui.match(/enum class Item\s*\{([^}]+)\}/)[1]), [
    ...names(family.match(/pub enum Family\s*\{([^}]+)\}/)[1]),
    'Gain', 'Static', 'HistoryGain', 'HistoryStatic', 'count',
  ])
})

test('current presentation is optional and cannot consume the reported result', () => {
  const binding = read('juce_shell/src/measure/AutoCurrentItemViewBinding.h')
  assert.match(binding, /readCurrentAutoItemForView/)
  assert.match(binding, /if \(! allowed\(\)\) return \{\};/)
  assert.match(binding, /void bindCurrentAutoItemView \(Processor&, Panel&, ExistingAllowed, long\) \{\}/)
  assert.doesNotMatch(binding, /readProductSnapshots\s*\(|read_result\s*\(|fileToken|serialize\s*\(|pub extern/)
  const bridge = read(signal + 'ProductSignalApi.h')
  assert.doesNotMatch(bridge.match(/struct Status\s*\{([\s\S]+?)\n};/)[1], /\bfamily\b|\bordinal\b|\bhz\b/)
  assert.match(bridge.match(/struct NativeResult\s*\{([\s\S]+?)\n};/)[1],
    /\bhz\b[\s\S]*?\bkind\b[\s\S]*?\bordinal\b/)
})

test('a stopped run retires the take; the visible result is not re-used as a substitute', () => {
  const resume = read(ffi + 'measure_product_resume.rs')
  assert.match(resume, /copy\.first\.pair\.run = copy\.session\.run_id\(\)\.get\(\);[\s\S]*?copy\.pending = None;/)
  const poll = read('juce_shell/src/measure/AutoCurrentItemViewPoll.h')
  assert.match(poll, /poll->serial <= lastPoll/)
  assert.match(poll, /poll->viewGeneration != viewGeneration/)
  assert.match(poll, /poll->expected.native.take <= retiredTake/)
  assert.match(read('juce_shell/src/measure/MeasureCurrentAutoItemView.h'), /currentAutoItem\.retireCurrent \(current.run\)/)
})

import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const file = p => fs.readFileSync(new URL('../' + p, import.meta.url), 'utf8')
const source = p => file('juce_shell/src/' + p)
const rust = p => file('crates/kirin_hypha_ffi/src/' + p)
test('ordinary current item has an additive fixed POD and writes only on success', () => {
  const fix = rust('measure_product_status.rs')
  assert.match(fix,/size_of::<ProductCurrentItemV1>\(\)/)
  assert.match(fix,/fn kirin_hypha_product_current_item[\s\S]*?Some\(item\)[\s\S]*?out\.write\(item\)/)
  assert.match(fix,/phase\.origin\.changed[\s\S]*?only_the_tail_is_left/)
  assert.match(source('signal/ProductCurrentItem.h'),/sizeof \(ProductCurrentItemV1\) == 80/)
})
test('ordinary binding and expected tuple come from active POST, never recovered rows', () => {
  const fix = source('signal/ProductLogicAutoPressController.h')
  const current = fix.slice(fix.indexOf('KirinHyphaProcessorBase::readCurrentAutoItemForView'))
  assert.match(current,/messageThread\(\).*role != Role::Post/)
  assert.match(current,/i\.stamp != p\.take/)
  assert.doesNotMatch(current.split('#include "ProductAutoEnd.h"')[0],/readProductSnapshots|NativeResult/)
  assert.match(source('PluginEditorCurrentAutoItem.h'),/OrdinaryCurrentBinding<KirinHyphaProcessorBase/)
  assert.match(source('signal/ProductRegistryFileRead.h'),/assignment != lease\.run/)
})
test('one speech output requires fresh, visible product evidence', () => {
  const v = source('measure/MeasureCurrentAutoItemView.h')
  assert.equal((v.match(/AccessibilityHandler::postAnnouncement/g)||[]).length,1)
  assert.match(v,/update->serial <= previousPoll/)
  assert.match(v,/isShowing\(\)/)
  assert.match(v,/screenReaderActive\(\)/)
})

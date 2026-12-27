import test from 'node:test'
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
const root=process.env.HYPHA_MENU_REVIEW_ROOT || process.cwd()
const src=readFileSync(resolve(root,'juce_shell/src/PluginEditorLiveBlind.cpp'),'utf8')
const ja=readFileSync(resolve(root,'juce_shell/src/HyphaJapaneseBlind.cpp'),'utf8')
test('round menu provides one explanatory section when all three actions are disabled',()=>{
 assert.match(src,/if \(!canChange\)\s+preference.addSectionHeader \(hypha::i18n::tr \("Round count is locked during preparation or after an answer or reveal."\)\)/)
 assert.match(ja,/"Round count is locked during preparation or after an answer or reveal.", u8"準備中、または回答・結果表示後は回数を変更できません。"/)
 for(const n of [481,485,490]) assert.match(src,new RegExp('preference.addItem \\('+n+',.+canChange'))
})
test('MATCH SPAN gives reason without altering gate or tick',()=>{
 assert.match(src,/if \(live.active\)\s+span.addSectionHeader \(hypha::i18n::tr \("End LISTEN before changing the match span."\)\)/)
 assert.match(ja,/"End LISTEN before changing the match span.", u8"LISTENを終了すると音量を合わせる範囲を変更できます。"/)
 assert.match(src,/span.addItem \(498, "LAST 4 s", !live.active, !processorRef.wholeMatchPreferred\(\)\)/)
 assert.match(src,/span.addItem \(499, "ALL PLAYED", !live.active, processorRef.wholeMatchPreferred\(\)\)/)
})

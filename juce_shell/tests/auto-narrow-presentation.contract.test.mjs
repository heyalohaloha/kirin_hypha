import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const root=process.env.HYPHA_NARROW_INPUT??new URL('../src/',import.meta.url)
const get=name=>fs.readFileSync(new URL((String(root).endsWith("/src/") && ["AutoNarrowChoice.h","MeasurePlanControlsLayout.h","AutoInventoryPainter.cpp"].includes(name)?"measure/":"")+name,String(root)),'utf8')
const helper=get('AutoNarrowChoice.h')
const menus=get('PluginEditorOperations.cpp')
const choices=get('MeasurePlanControlsLayout.h')
const faces=fs.readFileSync(new URL('../src/measure/MeasureAutoPlanChoice.h',import.meta.url),'utf8')
const paint=get('AutoInventoryPainter.cpp')
const tr=get('HyphaJapaneseObservatory.cpp')
const jp=Object.fromEntries([...tr.matchAll(/\{ (?:u8)?"([^"]+)", u8"([^"]+)" \}/g)].map(x=>x.slice(1)))
test('current locale keys support planned, observed and temporarily unavailable times',()=>{
  for(const [key,value] of [['AUTO duration','AUTOの長さ'],['Plan: about {minutes} min','計画：約{minutes}分'],['Time left: updating','残り時間更新中'],['Time left: …','残り時間更新中']]) {
    assert.equal(jp[key],value)
    assert.ok((paint+menus).includes(JSON.stringify(key)))
  }
  assert.match(paint,/timing == Time::plan/)
  assert.match(paint,/timing == Time::updating/)
  assert.doesNotMatch(paint,/a\.measured == 0 \? view\.autoPlanMinutes : 0/)
})
test('duration menu only exposes the same next-plan preference and never a start request',()=>{
  const route=menus.split('if (route == MenuRoute::measureAutoChoice)')[1].split('if (route == MenuRoute::measureAuto)')[0]
  assert.match(route,/measureFileModeGeneration\(\) == saveModeGeneration/)
  assert.match(route,/selectAutoPlanFromMenu/)
  assert.doesNotMatch(route,/requestProductStart|requestSignal/)
  assert.match(choices,/autoPlanMenuChoice\(\) < 0 \|\| plan > 1u\) return changedMeasureChoice\(\);[\s\S]{0,200}chooseAutoPlanForNextRun/)
  // QUICK と FULL はいつも両方の釦で、押すと次の一覧の好みだけが変わる。
  assert.match(faces,/autoQuick\.onClick = \[this\] \{ chooseAutoList \(0\); \};/)
  assert.match(faces,/autoFull\.onClick = \[this\] \{ chooseAutoList \(1\); \};/)
  assert.match(faces,/chooseAutoContinuation \(false\);[^\n]*\n\s*chooseAutoPlanForNextRun/)
  assert.doesNotMatch(faces,/requestProductStart|requestSignal/)
  assert.match(faces,/button\.setToggleState \(i == 0 \? over : ! over && autoPlanChoice == i - 1/)
  assert.match(menus,/duration\.addItem \(measureAutoQuickAction.*! resumes && choice == 0/)
  assert.match(menus,/duration\.addItem \(measureAutoFullAction.*! resumes && choice == 1/)
  assert.match(helper,/autoVisible && ! busy && \(inlineWidth == 0 \|\| resumable\)/)
})
test('reserved Stop/Save controls and nonrunning help are not overwritten by ETA',()=>{
  assert.match(choices,/show \(stopAuto, strip\.stop\)/)
  assert.match(choices,/autoVisible\) layoutMeasureFile/)
  assert.match(choices,/Stop now\. Items already measured are kept and can be saved\./)
  assert.match(paint,/const bool splitPath = ! running/)
  assert.match(paint,/running \? top\.removeFromLeft/)
  assert.match(paint,/heading == AutoHeading::interrupted/)
  assert.match(paint,/view\.nextStartReason\.isEmpty\(\)/)
  assert.match(paint,/! a\.status\.startsWith \("BLOCKED "\)/)
})

test('a wide interrupted run exposes QUICK through the duration menu without starting AUTO',()=>{
  assert.match(choices,/choiceInMenu \(autoPresented\(\), autoChoicePending\(\), measurement\.autoChoiceWidth,\s+measurement\.automatic\.resumable\)/)
  // A running measurement, or the question before the second press, keeps the list choice closed.
  assert.match(choices,/bool autoChoicePending\(\) const\s*\{\s*return measurement\.active\(\) \|\| measure_face::asksAfterQuiet/)
  assert.match(menus,/duration\.addItem \(measureAutoResumeAction/)
  assert.match(menus,/duration\.addItem \(measureAutoQuickAction/)
  assert.match(menus,/duration\.addItem \(measureAutoFullAction/)
  assert.match(choices,/if \(measurement\.automatic\.continuing\) chooseAutoContinuation \(false\)/)
})

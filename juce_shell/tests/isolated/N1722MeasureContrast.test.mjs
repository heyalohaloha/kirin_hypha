import test from 'node:test'
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
const root=process.env.HYPHA_CONTRAST_ROOT || process.cwd()
const L=hex=>[16,8,0].map((shift,i)=>{
 const n=((hex>>shift)&255)/255
 return (n<=.04045?n/12.92:((n+.055)/1.055)**2.4)*[.2126,.7152,.0722][i]
}).reduce((a,b)=>a+b,0)
const ratio=(a,b)=>(Math.max(L(a),L(b))+.05)/(Math.min(L(a),L(b))+.05)
for(const [f,count] of [['HyphaMeasurePainter.cpp',2],['HyphaMeasureSoundPainter.h',1]]) test(f+' reference guides meet 3:1 on their fixed panel',()=>{
 const s=readFileSync(resolve(root,'juce_shell/src',f),'utf8')
 const rows=[...s.matchAll(/g.setColour \(juce::Colour \{ 0xff([0-9a-f]{6}) \}\);\s+g.drawRect/g)]
 assert.equal(rows.length,count)
 for (const row of rows) assert.ok(ratio(parseInt(row[1],16),0x201e1b)>=3)
})
test('small uniform RGB lift preserves warmth with minimum lift on fixed backdrop',()=>{
 assert.ok(ratio(0x6e675f,0x201e1b)<3)
 assert.ok(ratio(0x6f6860,0x201e1b)>=3)
})

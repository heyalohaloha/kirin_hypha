import {readFileSync} from 'node:fs'
import {test} from 'node:test'
import assert from 'node:assert/strict'
import {writeFileSync} from 'node:fs'

function glyphWidths(path) {
  const b=readFileSync(path)
  const s=(at,n)=>b.toString('ascii',at,at+n)
  const u=(at)=>b.readUInt16BE(at)
  const w=(at)=>b.readUInt32BE(at)
  const f=s(0,4)==='ttcf' ? w(12) : 0
  const count=u(f+4)
  const tables={}
  for(let i=0;i<count;++i){const t=f+12+i*16;tables[s(t,4)]=w(t+8)}
  const units=u(tables.head+18), nmetrics=u(tables.hhea+34)
  const cmap=tables.cmap
  const maps=Array.from({length:u(cmap+2)},(_,i)=>cmap+w(cmap+4+8*i+4))
  const fmt=maps.find(p=>u(p)===4)
  assert.ok(fmt)
  const n=u(fmt+6)/2, end=fmt+14, start=end+2*n+2, delta=start+2*n, range=delta+2*n
  const gid=code=>{
    for(let i=0;i<n;++i){
      if(code<u(start+2*i)||code>u(end+2*i))continue
      const offset=u(range+2*i)
      if(!offset)return (code+u(delta+2*i))&65535
      const g=u(range+2*i+offset+2*(code-u(start+2*i)))
      return g ? (g+u(delta+2*i))&65535:0
    }
    return 0
  }
  return (txt,px)=>Array.from(txt,ch=>{
    const g=gid(ch.codePointAt(0))
    assert.ok(g,`missing glyph: ${ch} in ${path}`)
    return u(tables.hmtx+4*Math.min(g,nmetrics-1))*px/units
  }).reduce((a,b)=>a+b,0)
}
const fonts={
  en:glyphWidths(process.env.HYPHA_LATIN_FONT??'/System/Library/Fonts/HelveticaNeue.ttc'),
  ja:glyphWidths(process.env.HYPHA_JA_FONT??'/System/Library/Fonts/Hiragino Sans GB.ttc')
}
const labels={
 en:{stop:'Stop',quick:'QUICK',full:'FULL',eta:['Plan: 30 min','ETA updating','30 min left'],terminal:'Save result'},
 ja:{stop:'停止',quick:'QUICK',full:'FULL',eta:['予定：約30分','残り時間更新中','残り30分'],terminal:'結果を保存'}
}
const cases=[[300,200,4],[375,250,6],[450,300,8],[600,400,10],[900,600,14]]
const data=[]
function clamp(a,b,x){return Math.min(b,Math.max(a,x))}
for(const dpi of [1,1.25,1.5,2]) for(const [w,h,margin] of cases)for(const lang of ['en','ja'])for(const stage of ['before','running','stopped','complete']){
  const body=w-2*margin, inner=body-16
  const room=inner-Math.min(inner,clamp(144,210,inner-180))
  const stop=room<180?44:52
  const run=Math.min(room<440?128:146,Math.max(0,room-stop))
  const action=room-stop-run
  const spare=Math.max(0,action-(stage==='stopped'||stage==='complete' ? (room>=440?102:0):0)-6)
  const font=fonts[lang], s=labels[lang]
  const advance=Math.max(...[s.quick,s.full].map(x=>font(x,14*dpi)))
  const inlineWidth=advance/dpi+16
  const overflow=stage!=='running'&&inlineWidth>spare
  const reserve=Math.min(224,body-16-12-128-6)
  const eta=Math.max(...s.eta.map(x=>font(x,14*dpi)))
  const stopText=font(s.stop,14*dpi)
  data.push({dpi,w,h,lang,stage,old:stage==='running'?'n/a':overflow?'absent':'inline',
    fixed:stage==='running'?'n/a':overflow?'menu':'inline',spare,reserve,eta,stop,stopText})
}
test('5 sizes × JA/EN × 4 phases using actual local glyph advances; DPI is a projection',()=>{
  assert.equal(data.length,160)
  for(const d of data){
    assert.ok(d.stopText<=(d.stop-8)*d.dpi,JSON.stringify(d))
    if(d.stage==='running')assert.ok(d.eta<=d.reserve*d.dpi,JSON.stringify(d))
    else assert.notEqual(d.fixed,'absent')
  }
  const old=data.filter(d=>d.dpi===1&&d.old==='absent')
  assert.ok(old.length>=6)
  assert.equal(data.filter(d=>d.dpi===1&&d.w===300&&d.fixed==='menu').length,6)
  const cols=Object.keys(data[0])
  if(process.env.HYPHA_NARROW_MATRIX)writeFileSync(process.env.HYPHA_NARROW_MATRIX,cols.join('\t')+'\n'+data.map(d=>cols.map(c=>d[c]).join('\t')).join('\n')+'\n')
})

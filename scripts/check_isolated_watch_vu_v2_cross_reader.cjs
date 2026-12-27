'use strict'
const {readFileSync}=require('node:fs')
const assert=require('node:assert/strict')
const {test}=require('node:test')
const {createFastVuSidecarReader,parseFastVu}=require(require('node:path').resolve(process.argv[3]))
const data=JSON.parse(readFileSync(process.argv[2],'utf8'))
const source={hostPid:17,watchDawSessionId:'fixture-session',instanceId:'pre0',role:'PRE',owner:'017110b0-b100-4000-9000-110010011111',session:'fixture-session'}
const rows=label=>data.filter(([what])=>what===label)
for(const frames of [16384,32768]) test('v33z21 mock independent cursor -> OS 37766bca48 '+frames,()=>{
  const client=createFastVuSidecarReader(source)
  assert.equal(client.selected,false)
  const stream=rows('ready-'+frames)
  let old=null
  const unique=new Set()
  for(const [_,now,packet] of stream) {
    assert.equal(Buffer.byteLength(JSON.stringify(packet))<=4096,true)
    assert.equal(packet.points.length,49)
    assert.equal(packet.end.length,4)
    assert.ok(client.receive(JSON.stringify(packet),now))
    const found=client.sample(now)
    assert.ok(found&&found.frame<=packet.progress[2])
    assert.equal(found.observedAtMs,now)
    if (old) assert.equal(now-old,16)
    old=now
    unique.add(found.frame)
  }
  assert.equal(unique.size,stream.length)
  assert.ok(1000*(stream.length-1)/(stream.at(-1)[1]-stream[0][1])>=30)
  const [[_,now,waiting]]=rows('wait-'+frames)
  assert.ok(client.receive(JSON.stringify(waiting),now))
  assert.equal(client.sample(now),null)
  assert.equal(client.selected,true)
  assert.equal(client.receive(JSON.stringify(stream.at(-1)[2]),now),false)
  const other=createFastVuSidecarReader({...source,hostPid:18})
  assert.equal(other.receive(JSON.stringify(waiting),now),false)
  assert.equal(other.selected,false)
  const lost=createFastVuSidecarReader(source)
  assert.ok(lost.receive(JSON.stringify(stream[0][2]),stream[0][1]))
  assert.equal(lost.sample(stream[0][1]+101),null)
})
test('current OS selection is sticky after even initial waiting: do not publish for an unnegotiated small route',()=>{
 const client=createFastVuSidecarReader(source)
 const [[_,now,wire]]=rows('wait-16384')
 const legacy='{"v":1,"owner":"017110b0-b100-4000-9000-110010011111","seq":3,"sampled_at_ms":12345,"channels":2,"ahead_seconds":0.0,"position":[0.2,0.2],"velocity":[0.0,0.0]}'
 assert.ok(parseFastVu(legacy,{owner:source.owner,now:12345}))
 assert.ok(client.receive(JSON.stringify(wire),now))
 assert.ok(client.selected)
 assert.equal(client.sample(now),null)
})

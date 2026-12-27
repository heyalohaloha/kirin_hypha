import assert from 'node:assert/strict'
import {test} from 'node:test'
import {checkPair, parseDispatch, verdict} from './vu_dispatch.mjs'

const ms = 1000000n
const sample = {callback:100n*ms, previousEnd:128n*ms, flushed:150n*ms,
  notified:218n*ms,lastSound:200n*ms,post:232n*ms}
for (const [key,limit] of [['callback',118],['previous',90],['post',32]]) {
  test('inclusive deadline for '+key, () => {
    for (const delta of [-ms,0n,1n,ms]) {
      const input = {...sample}
      if (key === 'post') input.post += delta
      else input.notified += delta
      const gap = key === 'post' ? input.post-input.lastSound
        : input.notified-(key === 'previous' ? input.previousEnd : input.callback)
      assert.equal(gap, BigInt(limit)*ms+delta)
      assert.equal(verdict(input)[key],delta <= 0n)
    }
  })
}
test('join sender clocks without rounding the previous endpoint, mixing owners or assuming silence',()=>{
  const owner = 'a0000000-0000-4000-8000-000000000001'
  const vu = (seq,at) => parseDispatch(['vu_dispatch_v3',owner,0,seq,1000,at,at+1,
    0.046439909,at+2,at+4,at+5,at+6,1010].join('\t'))
  const first=vu(1,100000000), next=vu(2,146439909)
  assert.deepEqual(next.stages,[1e-6,1e-6,2e-6,1e-6,1e-6])
  assert.equal(first.endpoint,next.callback)
  const end=next.endpoint
  const fields = ['post_dispatch_v3',owner,0,3,'inactive',1100,end,end,end+1n,end+32n*ms,1132]
  const post = parseDispatch([...fields,0].join('\t'))
  assert.equal(parseDispatch([...fields,1100].join('\t')),null)
  assert.equal(post.scalar,null)
  assert.deepEqual(checkPair(first,next,post,end),{callback:true,previous:true,post:true})
  assert.equal(checkPair(first,next,{...post,state:'active',notified:post.notified+1n},end).post,false)
  assert.equal(checkPair(first,next,null,end),null)
  assert.equal(checkPair(first,next,{...post,owner:'other'},end),null)
  assert.equal(checkPair(first,next,{...post,seq:next.seq},end),null)
  assert.equal(checkPair(first,next,{...post,format:'1'},end),null)
  const continuing = {...post,seq:next.seq,state:'active',start:next.callback,
    measured:next.measured,flushed:next.flushed,notified:next.notified}
  assert.equal(checkPair(first,next,continuing,first.endpoint).post,true)
  assert.equal(checkPair(first,next,{...continuing,measured:next.measured+1n},first.endpoint),null)
  assert.equal(checkPair(first,{...next,format:'1'},post,end),null)
  assert.equal(checkPair(first,next,post,end+1n),null)
  assert.equal(verdict({...sample,flushed:sample.notified+1n}),null)
  assert.equal(parseDispatch('vu_dispatch_v3\t'+owner+'\t1'),null)
})

// Exercise every integral buffer size, including the initial quiet probe,
// the 12 ms switch, the first interior sample and the 75 ms withdrawal.
// Producer and workers have separate clocks on the same ns timeline.
function simulate(rate, frames, quantum, quiet) {
  const span = Math.floor(frames * 1e9 / rate)
  const tap = Math.min(1e6, Math.floor(span/4))
  const io = 2e6
  const wait = ns => Math.ceil(Math.max(1e6,ns)/quantum)*quantum
  const stop = Math.ceil(1e9/span)*span
  const points = Math.ceil(frames / Math.max(Math.ceil(rate/60),Math.ceil(frames/9)))
  let probe = wait(quiet), previousEnd = 0, observations = 0
  let fromStart = 0, fromPrevious = 0
  while (probe < stop + tap) {
    const origin = Math.floor((probe-tap)/span)*span
    const live = probe-origin < 75e6
    const changed = live && origin+span > previousEnd
    const work = changed ? io : 0
    if (changed) {
      const commit = probe + io
      fromStart = Math.max(fromStart,commit-origin)
      fromPrevious = Math.max(fromPrevious,commit-previousEnd)
      previousEnd = origin+span
      if (commit <= 1e9) observations += points
    }
    const period = live ? (span >= 12e6 ? 4e6 : 12e6) : quiet
    probe += work + wait(period-work)
  }
  // The ordinary POST owner wakes at detection of the tap or explicit stop.
  return {fromStart, fromPrevious, post:Math.max(fromPrevious,probe+io-stop),observations}
}

for (const rate of [44100,48000,96000]) {
  test('whole active callback timing and point count from 64 through 4096 at '+rate, t => {
    for (const [quantum,quiet] of [[1,16e6],[15625000,12e6]]) {
      const max = {fromStart:0, fromPrevious:0, post:0}
      let minPoints = Infinity
      for (let frames=64;frames<=4096;frames++) {
        const row = simulate(rate,frames,quantum,quiet)
        for (const key of Object.keys(max)) max[key] = Math.max(max[key],row[key])
        minPoints = Math.min(minPoints,row.observations)
      }
      t.diagnostic(JSON.stringify({rate,quantum,...max,minPoints}))
      assert.ok(max.fromStart <= 118e6)
      assert.ok(max.fromPrevious <= 90e6)
      assert.ok(max.post <= 32e6)
      assert.ok(minPoints >= 30)
    }
  })
}

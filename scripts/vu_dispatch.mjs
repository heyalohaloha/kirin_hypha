// Sender-only evidence. Times are on one bound monotonic clock, in ns.
// Negative lag is possible when the tap has already processed future audio.
import {readFileSync} from 'node:fs'
import {pathToFileURL} from 'node:url'

const ms = 1_000_000n
export function verdict({callback, previousEnd, lastSound, flushed, notified, post}) {
  if ([callback, previousEnd, lastSound, flushed, notified, post].some(t => typeof t !== 'bigint' || t <= 0n)
      || flushed < callback || notified < flushed || post < lastSound) return null
  return {
    callback: notified - callback <= 118n * ms,
    previous: notified - previousEnd <= 90n * ms,
    post: post - lastSound <= 32n * ms
  }
}

export function parseDispatch(line) {
  const [kind, owner, ...fields] = line.split('\t')
  if (!owner || !/^[\da-f]{8}-(?:[\da-f]{4}-){3}[\da-f]{12}$/.test(owner)) return null
  const ns = s => /^[1-9]\d{0,19}$/.test(s) && BigInt(s) < 2n**64n ? BigInt(s) : null
  const ordered = times => times.every((t,i) => t && (!i || t >= times[i-1]))
  if (kind === 'post_dispatch_v3' && fields.length === 10) {
    const [format,seq,state,at,start,measured,flushed,notified,wall,scalar] = fields
    if (!['active','inactive'].includes(state) || ![seq,at,wall].every(ns)
        || (scalar !== '0' && (!ns(scalar) || state === 'inactive'))
        || !/^\d+$/.test(format) || !ordered([start,measured,flushed,notified].map(ns))) return null
    return {owner, format, seq, state, at, wall, scalar:ns(scalar), start:ns(start), measured:ns(measured),
      flushed:ns(flushed), notified:ns(notified)}
  }
  if (kind !== 'vu_dispatch_v3' || fields.length !== 11) return null
  const [format,seq,at,start,measured,ahead,seen,begin,flushed,notified,wall] = fields
  const times = [start,measured,seen,begin,flushed,notified].map(ns)
  if (!ordered(times) || ![seq,at,wall].every(ns) || !/^\d+$/.test(format)
      || !/^\d+(?:\.\d+)?(?:e-\d+)?$/.test(ahead) || Number(ahead) > 1) return null
  const stages = times.slice(1).map((t,i) => Number(t-times[i])/1e6)
  return {owner, format, seq, at, wall, callback:times[0], measured:times[1], flushed:times[4],
    notified:times[5], endpoint:times[0]+BigInt(Math.round(Number(ahead)*1e9)), stages}
}

// Supply the independently established last-sound timestamp and the matching
// stop or continuation row explicitly. Never infer a stop from a missing file.
export function checkPair(previous, current, post, lastSound) {
  if (!previous?.callback || !current?.callback || !post?.state
      || previous.owner !== current.owner || post.owner !== current.owner
      || previous.format !== current.format || post.format !== current.format
      || BigInt(previous.seq) >= BigInt(current.seq) || previous.callback >= current.callback
      || previous.notified >= current.notified || BigInt(post.seq) < BigInt(current.seq)
      || (post.seq === current.seq && (post.state !== 'active'
          || post.start !== current.callback || post.measured !== current.measured))
      || (post.seq !== current.seq && post.start < current.measured)
      || post.measured < lastSound) return null
  return verdict({...current, previousEnd:previous.endpoint, post:post.notified, lastSound})
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  for (const file of process.argv.slice(2)) {
    for (const line of readFileSync(file,'utf8').split(/\r?\n/)) {
      if (!/^(vu|post)_dispatch_v3\t/.test(line)) continue
      const row = parseDispatch(line)
      if (!row) throw new Error('Invalid dispatch record')
      console.log(JSON.stringify(row, (_key,v) => typeof v === 'bigint' ? String(v) : v))
    }
  }
}

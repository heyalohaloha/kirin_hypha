import test from 'node:test'
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { resolve } from 'node:path'
const p = readFileSync(resolve(process.env.HYPHA_HOST_MATRIX_ROOT || process.cwd(),'juce_shell/src/PluginProcessorMeasurementIngress.cpp'),'utf8')
const section = p.slice(p.indexOf('else if (! externalVu)'),p.indexOf('const auto auxiliary ='))
test('local VU does not feed offline render PCM',()=>{
 assert.match(section,/if \(isNonRealtime\(\)\)\s+vuLiveTap.interrupt\(\);\s+else\s+vuLiveTap.pushWithSlices/)
})
test('ordinary capture and external VU invalidation are independent',()=>{
 assert.match(section,/kirin_hypha_watch_vu_publish \(hyphaHandle, 0, 0, 0, 0, 0, 0, 0\)/)
 assert.match(p,/return kirin_hypha_push_samples \(hyphaHandle, interleaveScratch.data\(\)/)
 assert.match(p,/const bool externalVu = ! isNonRealtime\(\)/)
})

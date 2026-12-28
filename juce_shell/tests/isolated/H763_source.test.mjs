import {test} from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const load=f=>fs.readFileSync(new URL('../../src/'+f,import.meta.url),'utf8');
test('native reference gain routes sanitize sample after selected gain, without widening admission',()=>{
 const n=load('reference_audition/ReferenceRuntimeV2Realtime.cpp');
 const b=load('reference_audition/ReferenceRuntimeV2BlindRealtime.cpp');
 const w=load('reference_audition/ReferenceWholeSongRealtime.cpp');
 assert.match(n,/buffer\.setSample \(c, f, hypha::finiteAudibleSample/);
 assert.match(n,/if \(!selected && rtNormalBlend == 0\.0f\)/);
 assert.match(b,/sourceFrame \* channels \+ channel\)\] \* gain\)\)/);
 assert.match(b,/! holdAllowed \|\| ! attenuationHoldActive/);
 assert.match(b,/hypha::applyFiniteAudibleGain \(buffer, heldALinearGain/);
 assert.match(w,/buffer\.setSample \(channel, frame, hypha::finiteAudibleSample \(output\)\)/);
 assert.match(w,/hypha::applyFiniteAudibleGain \(buffer, aGain\)/);
 assert.match(w,/normalReturnRequired\.store \(true/);
});
test('configuration is finite and bounded before integer cast; preparation resets authority explicitly',()=>{
 const h=load('AudibleRate.h'),s=load('live_compare/LiveCompareSession.h');
 assert.match(h,/std::isfinite \(rate\) && rate >= 8000\.0 && rate <= 384000\.0/);
 assert.match(s,/sampleRate = preparedRate\.update \(sampleRate\);[\s\S]{0,480}fadeFrames =/);
 assert.match(s,/preLevel\.settle \(1\.0f\);[^\n]*\n\s*guardRecovery\.configure \(sampleRate\);\n\s*guardRecovery\.reset\(\)/);
 assert.match(s,/if \(report\.verdict != Verdict::accepted\)[\s\S]{0,420}weight = 0\.0f;[^\n]*\n[\s\S]{0,180}return report/);
});

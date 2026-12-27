import {test} from 'node:test';
import assert from 'node:assert/strict';
import {studioOriginReview} from './StudioProOriginMaskReview.mjs';
test('v32s stage 4 with no mask is not attributed to a clock or latency', ()=>{
 assert.equal(studioOriginReview(undefined),null);
 assert.equal(studioOriginReview('4'),null);
 assert.equal(studioOriginReview(0x80),null);
});
test('v33z11+ stage 4 differentiates absent, unequally shifted, and matched observations', ()=>{
 assert.deepEqual(studioOriginReview(0x003),{latency:'both',origin:'missing', start:'missing',auxiliary:'missing-side'});
 assert.deepEqual(studioOriginReview(0x36c),{latency:'missing-side',origin:'different', start:'different',auxiliary:'both'});
 assert.deepEqual(studioOriginReview(0x3ff),{latency:'both',origin:'equal', start:'equal',auxiliary:'both'});
});

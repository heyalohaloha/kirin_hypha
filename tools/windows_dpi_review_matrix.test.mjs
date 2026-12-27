import test from 'node:test';
import assert from 'node:assert/strict';
import {projection,matrix,classifyObservation} from './windows_dpi_review_matrix.mjs';
test('five hosts, four OS scales, five independent plug-in presets',()=>{
 const rows=matrix();assert.equal(rows.length,100);assert.equal(new Set(rows.map(r=>[r.host,r.osScale,r.preset].join('/'))).size,100);
 assert.ok(rows.every(r=>r.actualHostScale===null&&r.render==='not_observed'&&r.hit==='not_observed'));
});
test('default 200% is 600 logical, scale once; integer covering geometry',()=>{
 assert.deepEqual([1,1.25,1.5,2].map(s=>{const p=projection(600,400,s,12);return [p.widthPx,p.heightPx,p.fontHeightNominalPx]}),[[600,400,12],[750,500,15],[900,600,18],[1200,800,24]]);
 assert.equal(projection(375,250,1.25,11).widthPx,469);
 assert.equal(projection(375,250,1.25,11).heightPx,313);
});
test('one logical pixel is not assumed to be one device pixel',()=>{assert.equal(projection(300,200,1.25,11).strokeNominalPx,1.25);});
test('actual effective host scale is recorded separately; no release grade',()=>{
 const expected=matrix().find(x=>x.osScale===125&&x.preset===200);
 assert.deepEqual(classifyObservation(expected),{state:'not_observed'});
 assert.deepEqual(classifyObservation(expected,{widthPx:750}),{state:'incomplete'});
 const r=classifyObservation(expected,{effectiveScale:1,widthPx:600,heightPx:400,glyphReadable:true,strokeVisible:false,clickMatches:true});
 assert.equal(r.osScale,125);assert.equal(r.effectiveScale,1);assert.equal(r.sizeWithinOnePx,true);assert.equal(r.strokeVisible,false);assert.equal(r.releaseGrade,'not_assessed');
});
test('invalid dimensions are rejected rather than guessed',()=>{assert.throws(()=>projection(300,200,NaN,11));});

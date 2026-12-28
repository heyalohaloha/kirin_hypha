import {test} from 'node:test';import assert from 'node:assert/strict';
import {validateAuPayload} from './pkg_au_payload_identity.mjs';
const base={type:'aufx',manufacturer:'Kirn',subtype:'Khpr'};
test('PRE and POST match different AU tuples',()=>{
  assert.equal(validateAuPayload([base],'PRE'),base);
  assert.equal(validateAuPayload([{...base,subtype:'Khpo'}],'POST').subtype,'Khpo');
});
test('ambiguous records, wrong role, type or manufacturer do not attest AU identity',()=>{
  for(const value of [null,[],[base,base],[null],[{...base,type:'aumf'}],[{...base,manufacturer:'Other'}],[{...base,subtype:'Khpo'}]]) assert.throws(()=>validateAuPayload(value,'PRE'));
  assert.throws(()=>validateAuPayload([base],'POST'));assert.throws(()=>validateAuPayload([base],'other'));
});

import test from 'node:test';import assert from 'node:assert/strict';
// Synthetic snapshot transaction, no native API/child process.
const row=(pid,birth,name)=>({pid,birth,name});
class Picker {
 constructor(snapshot){this.snapshot=snapshot;this.generation=1;this.result=[];this.notice='';this.open=true}
 click(generation,index,now,peer=true){
  if(!this.open||generation!==this.generation)return;
  if(!peer){this.open=false;this.result.push(null);return;}
  if(index===-1){this.open=false;this.result.push(null);return;}
  const shown=this.snapshot[index];if(!shown)return;
  if(now.some(x=>x.pid===shown.pid&&x.birth===shown.birth)){this.open=false;this.result.push(shown);return;}
  this.snapshot=now;this.generation++;this.notice=now.length?'That app has quit. Choose another app.':'No apps available';
 }
}
test('departed click changes snapshot only after action and produces no wire decision',()=>{
 const a=row(2,10,'A'),b=row(3,20,'B'),c=row(4,30,'C'),p=new Picker([a,b]);
 p.click(1,0,[b,c]);assert(p.open);assert.equal(p.result.length,0);assert.equal(p.notice,'That app has quit. Choose another app.');
 p.click(1,1,[b,c]);assert.equal(p.result.length,0);p.click(2,1,[b,c]);assert.deepEqual(p.result,[c]);
});
test('reused PID cannot grant new process from original click',()=>{
 const p=new Picker([row(2,10,'A')]);const fresh=row(2,11,'A');
 p.click(1,0,[fresh]);assert.equal(p.result.length,0);p.click(2,0,[fresh]);assert.deepEqual(p.result,[fresh]);
});
test('no remaining candidates keeps window with existing empty text and normal cancel',()=>{
 const p=new Picker([row(2,10,'A')]);p.click(1,0,[]);assert(p.open);assert.equal(p.notice,'No apps available');p.click(2,-1,[]);assert.deepEqual(p.result,[null]);
});
test('peer lost is not a refresh and no source',()=>{const p=new Picker([row(2,10,'A')]);p.click(1,0,[],false);assert(!p.open);assert.deepEqual(p.result,[null]);});

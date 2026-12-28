import test from 'node:test';
import assert from 'node:assert/strict';
// TEST ONLY synthetic row/session model. No COM, actual volume, or child process.
const low=.0001;
const rec=(key,birth,prior,group='app@deviceA')=>({key,birth,prior,group});
const live=(key,birth,volume,group='app@deviceA',failure=false)=>({key,birth,volume,group,failure});
function settle(records,sessions){
 const owed=[], exact=new Set(), fallback=[];
 for(const row of records){
  const s=sessions.find(x=>x.key===row.key&&x.birth===row.birth&&x.group===row.group);
  if(!s){fallback.push(row);continue;}
  exact.add(s);
  if(s.failure){owed.push(row);continue;}
  if(s.volume===low)s.volume=row.prior;
 }
 for(const group of new Set(fallback.map(x=>x.group))){
  const rows=fallback.filter(x=>x.group===group);
  const current=sessions.filter(x=>x.group===group&&!exact.has(x));
  let settled=current.length>0;
  for(const s of current){
   if(s.failure){settled=false;continue;}
   if(s.volume===low)s.volume=Math.min(...rows.map(x=>x.prior));
   else if(!rows.every(x=>s.birth>x.birth))settled=false;
  }
  if(!settled)owed.push(...rows);
 }
 return owed;
}
test('exact restores each at its prior before any broad minimum',()=>{
 const a=live('oldA',1,low),b=live('newC',3,low);
 assert.deepEqual(settle([rec('oldA',1,.8),rec('oldB',2,.3)],[a,b]),[]);
 assert.deepEqual([a.volume,b.volume],[.8,.3]);
});
test('two unequal old rows and one new receives minimum independent of order',()=>{
 for(const rows of [[rec('oldA',1,.8),rec('oldB',2,.3)],[rec('oldB',2,.3),rec('oldA',1,.8)]]){
  const a=live('new',3,low);assert.deepEqual(settle(rows,[a]),[]);assert.equal(a.volume,.3);
 }
});
test('one old row and two new lowered sessions restores both',()=>{
 const a=live('newA',2,low),b=live('newB',3,low);
 assert.deepEqual(settle([rec('old',1,.6)],[a,b]),[]); assert.deepEqual([a.volume,b.volume],[.6,.6]);
});
test('second old record sees already returned lower volume as settled, retain user .30 and 0',()=>{
 const a=live('newA',3,.3),b=live('newB',4,0);
 assert.deepEqual(settle([rec('oldA',1,.8),rec('oldB',2,.3)],[a,b]),[]);
 assert.deepEqual([a.volume,b.volume],[.3,0]);
});
test('failed exact is not overridden by broad fallback',()=>{
 const a=live('oldA',1,low,'app@deviceA',true),b=live('new',3,low);
 assert.deepEqual(settle([rec('oldA',1,.8),rec('oldB',2,.3)],[a,b]),[rec('oldA',1,.8)]);
 assert.deepEqual([a.volume,b.volume],[low,.3]);
});
test('one failed target retains debt across retry, settled peer untouched',()=>{
 const a=live('newA',2,low),b=live('newB',3,low,'app@deviceA',true),r=rec('old',1,.6);
 assert.deepEqual(settle([r],[a,b]),[r]);assert.equal(a.volume,.6);
 b.failure=false;assert.deepEqual(settle([r],[a,b]),[]);assert.equal(b.volume,.6);
});
test('another endpoint and unrelated app never receive writes',()=>{
 const a=live('newA',3,low,'app@deviceB'),b=live('newB',4,low,'other@deviceA'),r=rec('old',1,.6);
 assert.deepEqual(settle([r],[a,b]),[r]);assert.deepEqual([a.volume,b.volume],[low,low]);
});
test('no present session preserves debt until restart',()=>{const r=rec('old',1,.6);assert.deepEqual(settle([r],[]),[r]);});

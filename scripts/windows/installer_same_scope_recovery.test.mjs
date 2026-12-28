import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import {createHash} from 'node:crypto';
const read=name=>fs.readFileSync(new URL(name,import.meta.url),'utf8');
const src=read('./kirin-hypha-installer.iss');
const sha=b=>createHash('sha256').update(b).digest('hex');
test('source has no destructive InstallDelete, stages exact scope, verifies shipped SHA, and finalizes only after verification',()=>{
 assert.doesNotMatch(src,/^\[InstallDelete\]$/m);
 assert.match(src,/HyphaPreVst3SHA GetSHA256OfFile\(PreBundle/);
 assert.match(src,/HyphaPreAaxSHA GetSHA256OfFile\(PreAaxBundle/);
 const prepare=src.split('function HyphaScopePrepare')[1].split('function HyphaScopeVerify')[0];
 assert.match(prepare,/SaveStringToFile\(Hold \+ '\.receipt'[\s\S]*RenameFile\(Target, Hold\)/);
 assert.match(prepare,/not HyphaScopeRestore/);
 assert.match(prepare,/HyphaHoldVerified\(Hold\)[\s\S]*HyphaHoldReceipt\(Hold\)[\s\S]*HyphaSetAsidePartial\(Target, Hold\)[\s\S]*RenameFile\(Hold, Target\)/);
 const verify=src.split('function HyphaScopeVerify')[1].split('function HyphaScopeFinalize')[0];
 assert.match(verify,/GetSHA256OfFile\(Binary\), HyphaScopeHashes\[I\]/);
 const done=src.split('procedure CurStepChanged')[1].split('function GetCustomSetupExitCode')[0];
 assert.match(done,/CurStep = ssInstall[\s\S]*HyphaScopePrepare[\s\S]*Abort/);
 assert.ok(done.indexOf('HyphaScopeVerify')<done.indexOf('HyphaScopeFinalize'));
 assert.ok(done.indexOf('HyphaScopeVerify')<done.indexOf('HyphaUserFinalizeCommand'));
 assert.match(src,/procedure DeinitializeSetup\(\);[\s\S]*HyphaScopeRestore/);
 assert.match(src,/HyphaScopeHashes\[2\]/);
});
test('Windows APP uses runtime registration and symmetrical release, not installer helper registration',()=>{
 const files=src.split('[Files]')[1].split('[CustomMessages]')[0];
 assert.doesNotMatch(files,/HyphaAppHelper|\.exe"/);
 const worker=read('../../juce_shell/src/app_compare/PostAppWinDirectWorker.cpp.inc');
 const sessions=read('../../juce_shell/src/app_compare/PostAppWinDirectSessions.cpp.inc');
 assert.match(worker,/RegisterAudioSessionNotification/);assert.match(worker,/UnregisterAudioSessionNotification/);
 assert.match(sessions,/RegisterSessionNotification/);assert.match(sessions,/UnregisterSessionNotification/);
 assert.match(sessions,/~Subscription\(\)/);
});
// A file-tree oracle for the Pascal protocol, not execution of a Windows installer.
function fixture(t){
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'w2-scope-'));t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
 const file=(p,v)=>{fs.mkdirSync(path.dirname(p),{recursive:true});fs.writeFileSync(p,v);};
 const targets=['PRE','POST'].map(role=>path.join(root,'VST3','Kirin Hypha '+role+'.vst3'));
 const hold=p=>path.join(root,'Kirin Hypha Setup Same Scope Recovery',path.basename(p));
 const marker=p=>path.join(p,'Contents','plugin');
 for(const p of targets)file(marker(p),'1.1.59');
 const aax=path.join(root,'Avid','Audio','Plug-Ins','Kirin Hypha PRE.aaxplugin','marker');file(aax,'keep AAX');
 const project=path.join(root,'user','project.wav');file(project,'keep project');
 const moved=[];
 function restore(){
  for(const p of moved){
   const h=hold(p);
   if(fs.existsSync(h)&&!fs.existsSync(p))fs.renameSync(h,p);
  }
 }
 function stage(locked=-1){
  for(const p of targets)if(fs.existsSync(hold(p)))return false;
  for(const [i,p] of targets.entries()){
   if(i===locked){restore();return false;}
   const h=hold(p);fs.mkdirSync(path.dirname(h),{recursive:true});
   file(h+'.receipt','KirinHyphaSameScopeRecoveryV1');fs.renameSync(p,h);moved.push(p);
  }return true;
 }
 function newPayload(index,content='1.1.60'){file(marker(targets[index]),content);}
 function verify(){return targets.every(p=>fs.existsSync(marker(p))&&sha(fs.readFileSync(marker(p)))===sha('1.1.60'));}
 function finalize(){
  if(!verify())return false;
  for(const p of moved){fs.rmSync(hold(p),{recursive:true,force:true});fs.unlinkSync(hold(p)+'.receipt');}
  return true;
 }
 return {root,stage,restore,newPayload,verify,finalize,targets,hold,marker,aax,project};
}
test('file-tree oracle: second locked role reverses first move; no unrelated bytes touched',t=>{
 const f=fixture(t);assert.equal(f.stage(1),false);for(const p of f.targets)assert.equal(fs.readFileSync(f.marker(p),'utf8'),'1.1.59');
 assert.equal(fs.readFileSync(f.aax,'utf8'),'keep AAX');assert.equal(fs.readFileSync(f.project,'utf8'),'keep project');
});
test('file-tree oracle: incomplete update retains old; exact new bytes permit cleanup only after both roles',t=>{
 const f=fixture(t);assert.equal(f.stage(),true);f.newPayload(0);
 assert.equal(f.finalize(),false);assert.ok(f.targets.every(p=>fs.existsSync(f.hold(p))));
 f.newPayload(1,'wrong');assert.equal(f.finalize(),false);f.newPayload(1);
 assert.equal(f.finalize(),true);assert.ok(f.targets.every(p=>!fs.existsSync(f.hold(p))));
 assert.equal(fs.readFileSync(f.aax,'utf8'),'keep AAX');
});
test('file-tree oracle: interrupted old backup is not overwritten by a second operation',t=>{
 const f=fixture(t);assert.equal(f.stage(),true);assert.equal(f.stage(),false);
 for(const p of f.targets)assert.equal(fs.readFileSync(f.marker(f.hold(p)),'utf8'),'1.1.59');
 f.restore();for(const p of f.targets)assert.equal(fs.readFileSync(f.marker(p),'utf8'),'1.1.59');
});

// Runs the installer's own recovery procedures (not a hand-written copy of them): the small Pascal
// subset they use is translated to JavaScript and executed on an in-memory file tree. Inno Setup's
// file copy is imitated; a real Windows run is still required.
// HYPHA_ISS=<older .iss> runs the same scenarios against another version of the script.
function toJs(source){
 const tokens=source.match(/\/\/[^\n]*|'(?:''|[^'])*'|\$[0-9A-Fa-f]+|\d+|[A-Za-z_]\w*|:=|<>|<=|>=|\s+|./g).filter(t=>!/^(\s|\/\/)/.test(t));
 let at=0;const peek=()=>(tokens[at]??'').toLowerCase(),next=()=>tokens[at++];
 const eat=word=>{const t=next();assert.equal(t?.toLowerCase(),word,'near '+tokens.slice(at-8,at+3).join(' '));};
 const accept=word=>peek()===word&&(at++,true);
 function primary(){
  const t=next();
  if(t==='('){const e=expr();eat(')');return '('+e+')';}
  if(t.toLowerCase()==='not')return '!'+primary();
  if(t[0]==="'")return JSON.stringify(t.slice(1,-1).replace(/''/g,"'"));
  if(t[0]==='$')return '0x'+t.slice(1);
  let out={true:'true',false:'false'}[t.toLowerCase()]??t;
  // Pascal calls a function without arguments by its name alone.
  if(/^HyphaScope(Plan|Prepare|Verify|Finalize|Restore|Sweep)$/.test(out)&&peek()!=='(')out+='()';
  for(;;){
   if(accept('(')){const a=[];if(!accept(')')){do a.push(expr());while(accept(','));eat(')');}out+='('+a.join(',')+')';}
   else if(accept('[')){out+='['+expr()+']';eat(']');}
   else if(accept('.'))out+='.'+next();
   else return out;
  }
 }
 function term(){let l=primary();while(accept('and')){const r=primary();l=/0x/.test(r)?`(${l} & ${r})`:`(${l} && ${r})`;}return l;}
 function sum(){let l=term();for(;;){if(accept('+'))l+=' + '+term();else if(accept('-'))l+=' - '+term();else if(accept('or'))l+=' || '+term();else return l;}}
 function expr(){const l=sum();const op={'=':'===','<>':'!==','<':'<','>':'>','<=':'<=','>=':'>='}[peek()];if(!op)return l;at++;return `${l} ${op} ${sum()}`;}
 function statement(){
  if(accept('begin')){const b=[];while(!accept('end')){if(!accept(';'))b.push(statement());}return '{'+b.join('\n')+'}';}
  if(accept('if')){const c=expr();eat('then');const a=statement();return accept('else')?`if(${c}){${a}}else{${statement()}}`:`if(${c}){${a}}`;}
  if(accept('for')){const v=next();eat(':=');const a=expr();eat('to');const b=expr();eat('do');return `for(${v}=${a};${v}<=${b};${v}++){${statement()}}`;}
  if(accept('try')){const a=[],b=[];while(!accept('except')){if(!accept(';'))a.push(statement());}while(!accept('end')){if(!accept(';'))b.push(statement());}return `try{${a.join('\n')}}catch(e){${b.join('\n')}}`;}
  if(accept('continue'))return 'continue;';
  if(accept('exit'))return 'return Result;';
  if(accept('abort'))return 'throw new Error("Abort");';
  const target=primary();
  if(accept(':='))return `${target} = ${expr()};`;
  return /\)$/.test(target)?target+';':target+'();';
 }
 const out=[];
 while(at<tokens.length){
  const kind=next().toLowerCase();assert.ok(kind==='function'||kind==='procedure',kind);
  const name=next(),args=[],locals=['Result'];
  if(accept('(')){while(!accept(')')){const t=next();if(t===':'){next();}else if(t!==','&&t!==';')args.push(t);}}
  if(accept(':'))next();
  eat(';');
  if(accept('var'))while(peek()!=='begin'){const t=next();if(t===':'){while(next()!==';');}else if(t!==',')locals.push(t);}
  const body=statement();eat(';');
  out.push(`function ${name}(${args}){let ${locals.join(',')};${locals.includes('R')?'R={};':''}${body}\nreturn Result;}`);
 }
 return out.join('\n');
}
function installerCode(){
 const raw=process.env.HYPHA_ISS?fs.readFileSync(process.env.HYPHA_ISS,'utf8'):src;
 const text=raw.replace(/\r\n/g,'\n').replace(/^#ifdef WithAax\n(?:(?!^#(?:else|endif)).*\n)*(?:#else\n((?:(?!^#endif).*\n)*))?#endif\n/gm,(all,other)=>other??'');
 const cut=(from,to)=>{const a=text.indexOf(from),b=text.indexOf(to,a);assert.ok(a>=0&&b>a,from);return text.slice(a,b);};
 return toJs([cut('procedure HyphaScopePlan;','function PrepareToInstall'),
  cut('procedure CurStepChanged','function GetCustomSetupExitCode'),
  cut('procedure DeinitializeSetup','function UpdateReadyMemo')].join('\n'))
  .replace('"{#HyphaPreVst3SHA}"','"new PRE"').replace('"{#HyphaPostVst3SHA}"','"new POST"')
  // LoadStringFromFile has a var parameter.
  .replace(/LoadStringFromFile\((.+?),Stamp\)/g,'((Stamp = TREE.get($1)) !== undefined)');
}
const ROOT='C:\\cf',VST=ROOT+'\\VST3',RECOVERY=ROOT+'\\Kirin Hypha Setup Same Scope Recovery';
const ROLES=['PRE','POST'];
const target=r=>`${VST}\\Kirin Hypha ${r}.vst3`,binary=r=>`${target(r)}\\Contents\\x86_64-win\\Kirin Hypha ${r}.vst3`;
const held=r=>`${RECOVERY}\\Kirin Hypha ${r}.vst3`;
const OWNED='KirinHyphaSameScopeRecoveryV1';
function machine(){
 const tree=new Map(); // path -> null (folder) or file text
 const parent=p=>p.includes('\\')?p.slice(0,p.lastIndexOf('\\')):'';
 const mkdir=p=>{if(p){mkdir(parent(p));if(!tree.has(p))tree.set(p,null);}return true;};
 const write=(p,v)=>{mkdir(parent(p));tree.set(p,v);return true;};
 const under=p=>[...tree.keys()].filter(k=>k===p||k.startsWith(p+'\\'));
 const undeletable=new Set();
 const api={
  ExpandConstant:s=>s.replaceAll('{autocf}',ROOT).replaceAll('{commoncf}',ROOT),
  SetArrayLength:(a,n)=>{a.length=n;for(let i=0;i<n;i++)a[i]??=false;},GetArrayLength:a=>a.length,
  ExtractFileDir:parent,ExtractFileName:p=>p.slice(p.lastIndexOf('\\')+1),
  FileOrDirExists:p=>tree.has(p),DirExists:p=>tree.get(p)===null,FileExists:p=>typeof tree.get(p)==='string',
  ForceDirectories:mkdir,
  RenameFile:(a,b)=>{if(!tree.has(a)||tree.has(b))return false;for(const k of under(a)){const v=tree.get(k);tree.delete(k);tree.set(b+k.slice(a.length),v);}return true;},
  DelTree:p=>{if(undeletable.has(p))return false;under(p).forEach(k=>tree.delete(k));return true;},
  DeleteFile:p=>typeof tree.get(p)==='string'&&tree.delete(p),
  RemoveDir:p=>under(p).length===1&&tree.delete(p),
  SaveStringToFile:(p,v)=>write(p,v),
  IntToStr:String,CompareText:(a,b)=>a.toLowerCase()===b.toLowerCase()?0:1,
  GetSHA256OfFile:p=>tree.get(p),CustomMessage:n=>n,Log:()=>{},SuppressibleMsgBox:()=>{},
  FindFirst:(p,r)=>tree.has(p)&&(r.Attributes=16,true),FindClose:()=>{},
 };
 const boot=new Function(...Object.keys(api),'TREE',`
  let HyphaScopePending=false,HyphaStagePending=false,HyphaCleanupIncomplete=false;
  const HyphaScopeTargets=[],HyphaScopeBinaries=[],HyphaScopeHashes=[],HyphaScopeMoved=[];
  const ssInstall=1,ssDone=2,mbError=0,MB_OK=0,IDOK=1;
  ${installerCode()}
  return {CurStepChanged,DeinitializeSetup,ssInstall,ssDone};`);
 // One Setup process. failAt: the copy stops at that role (0 PRE, 1 POST) and leaves a broken file.
 function run(failAt=-1){
  const setup=boot(...Object.values(api),tree);
  try{setup.CurStepChanged(setup.ssInstall);}catch(e){if(e.message!=='Abort')throw e;setup.DeinitializeSetup();return 'refused';}
  for(const [i,r] of ROLES.entries()){
   if(i===failAt){write(binary(r),'broken');setup.DeinitializeSetup();return 'failed';}
   write(binary(r),'new '+r);
  }
  setup.CurStepChanged(setup.ssDone);setup.DeinitializeSetup();return 'installed';
 }
 mkdir(VST);
 const version=()=>ROLES.map(r=>tree.get(binary(r)));
 const old=()=>ROLES.forEach(r=>write(binary(r),'old '+r));
 const setAside=(r,stamp=OWNED)=>{mkdir(RECOVERY);api.RenameFile(target(r),held(r));if(stamp)write(held(r)+'.receipt',stamp);};
 return {tree,run,write,version,old,setAside,undeletable,leftovers:()=>under(RECOVERY)};
}
const OLD=['old PRE','old POST'],NEW=['new PRE','new POST'];
for(const times of [1,2,3])for(const failAt of [0,1])
test(`installer code: ${times} stopped attempt(s) at ${ROLES[failAt]} keep the previous version in place, then install`,()=>{
 const m=machine();m.old();
 for(let i=0;i<times;i++){assert.equal(m.run(failAt),'failed');assert.deepEqual(m.version(),OLD,'attempt '+(i+1));}
 assert.equal(m.run(),'installed');assert.deepEqual(m.version(),NEW);assert.deepEqual(m.leftovers(),[]);
});
test('installer code: a marked leftover alone does not block restoring and is removed after success',()=>{
 const m=machine();m.old();
 m.write(held('PRE')+'.interrupted\\x','broken');m.write(held('PRE')+'.interrupted.receipt',OWNED);
 assert.equal(m.run(0),'failed');assert.deepEqual(m.version(),OLD);
 assert.equal(m.run(),'installed');assert.deepEqual(m.leftovers(),[]);
});
test('installer code: a set-aside copy alone (power loss) returns to its place',()=>{
 const m=machine();m.old();for(const r of ROLES)m.setAside(r);
 assert.equal(m.run(0),'failed');assert.deepEqual(m.version(),OLD);
 assert.equal(m.run(),'installed');assert.deepEqual(m.version(),NEW);assert.deepEqual(m.leftovers(),[]);
});
test('installer code: set-aside copy plus broken new files: previous version comes back before retrying',()=>{
 const m=machine();m.old();for(const r of ROLES){m.setAside(r);m.write(binary(r),'broken');}
 assert.equal(m.run(1),'failed');assert.deepEqual(m.version(),OLD);
 assert.equal(m.run(),'installed');assert.deepEqual(m.version(),NEW);assert.deepEqual(m.leftovers(),[]);
});
test('installer code: unmarked items with the same names are never removed or moved',()=>{
 const m=machine();m.old();const mine=held('PRE')+'.interrupted\\mine';m.write(mine,'user file');
 for(let i=0;i<2;i++){assert.equal(m.run(0),'failed');assert.deepEqual(m.version(),OLD);}
 assert.equal(m.run(),'installed');assert.equal(m.tree.get(mine),'user file');
 const n=machine();n.old();n.setAside('PRE',null);n.write(binary('PRE'),'someone else');
 assert.equal(n.run(),'refused');assert.deepEqual(n.version(),['someone else','old POST']);
 assert.equal(n.tree.get(held('PRE')+'\\Contents\\x86_64-win\\Kirin Hypha PRE.vst3'),'old PRE');
});
test('installer code: an old copy that could not be deleted after a verified install is never brought back',()=>{
 const m=machine();m.old();m.undeletable.add(held('PRE'));
 assert.equal(m.run(),'installed');assert.deepEqual(m.version(),NEW);
 m.undeletable.clear();m.write(held('PRE')+'\\Contents\\x86_64-win\\Kirin Hypha PRE.vst3','half deleted');
 assert.equal(m.run(0),'failed');assert.deepEqual(m.version(),NEW);
});

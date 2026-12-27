// Read-only card checker. Observations are human evidence, not an automatic release decision.
import {readFileSync,realpathSync,lstatSync,readdirSync} from 'node:fs';
import {resolve,relative,isAbsolute} from 'node:path';
import {createHash} from 'node:crypto';
import {pathToFileURL} from 'node:url';
import {audit,compareLensObservation} from './measure_row_saved_file_audit.mjs';
import {checkMeasure} from './check_n1668_measure_readback.mjs';
const sha=b=>createHash('sha256').update(b).digest('hex');
const hash=x=>typeof x==='string'&&/^[0-9a-f]{64}$/.test(x);
const commit=x=>typeof x==='string'&&/^[0-9a-f]{40}$/.test(x);
const text=x=>typeof x==='string'&&!!x.trim();
const pos=x=>Number.isSafeInteger(x)&&x>0;
const number=x=>typeof x==='number'&&Number.isFinite(x);
const json=b=>JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(b));
const validTime=x=>text(x)&&/^\d{4}-\d\d-\d\dT/.test(x)&&Number.isFinite(Date.parse(x));
function read(root,name){
 if(!text(name)||isAbsolute(name))throw Error('相対ファイル名が必要');
 const p=realpathSync(resolve(root,name)),r=relative(root,p),s=lstatSync(p);
 if(isAbsolute(r)||r==='..'||r.startsWith('../')||r.startsWith('..\\')||!s.isFile()||s.size<1||s.size>16*1024*1024)throw Error('指定フォルダの通常ファイルのみ');
 const b=readFileSync(p);if(b.length!==s.size)throw Error('サイズ変化');return b;
}
const steps={S1:'MEASURE → SOUND → 指定素材と開始状態を確認',A1:'MEASURE → AUTO → 停止中の開始を記録',G1:'MEASURE → SIGNAL → 停止中の開始を記録',
 S2:'SOUND → 当回のPRE/POSTと区間・単位を確認',A2:'AUTO → 完走と当回のPRE/POST・区間・単位を確認',G2:'SIGNAL → 完走と当回のPRE/POST・区間・単位を確認',
 S3:'SOUND → 保存 → 当回ファイルを受渡先で確認',A3:'AUTO → 保存 → 当回ファイルとCSVを照合',G3:'SIGNAL → 保存 → 当回ファイルを受渡先で確認',
 S4:'Lens → 当回SOUND原本を通常入口から開く',A4:'Lens → 当回AUTO原本を通常入口から開く',G4:'Lens → 当回SIGNAL原本を通常入口から開く',
 '1':'REFERENCE → APP → PRE/POSTと比較メニュー','2':'APP → 試験アプリを選ぶ','3':'APP再生 → 独立の出力識別','4':'比較メニュー → 音量を合わせる → 入出力確認','5':'比較メニュー → 別のアプリを選ぶ → 入出力確認','6':'別のアプリを選ぶ → 未選択で閉じる → 元の実音と状態確認','7':'DAW → 出力識別','8':'比較を終了（DAWに戻る）→ 出力識別','9':'終了後・再開後の候補版画面 → 古い案内の有無を確認'};
const label=x=>String(x??'').toLowerCase().replace(/\s/g,'');
function match(a,b){const canonical=x=>({macos:'mac',bitwigstudio:'bitwig',cakewalksonar:'sonar',cubase16:'cubase'}[label(x)]??label(x));return canonical(a)===canonical(b)}
const has=(o,k)=>Object.hasOwn(o,k);
export function verifyCard(card,root,index){
 root=realpathSync(root);
 if(!commit(index.candidateCommit)||!text(index.candidate)||!pos(index.rate)||!pos(index.buffer)||!validTime(index.startedAt)||index.card!==card.code+'-'+card.part||!Array.isArray(index.runs))throw Error('カード・候補commit・測定条件・開始時刻が必要');
 const results=[], mixed=[], artifacts=new Map(), conflicts=new Set(), runs=new Map();
 // For restart, preserve the exact current card identity; no prior local result may remove rows.
 const cardIdentity=sha(Buffer.from(JSON.stringify(card)));
 if(index.resumeCardIdentity!==undefined&&index.resumeCardIdentity!==cardIdentity)throw Error('再開カード不一致。現在のカードを再判定');

 // A raw measurement may support multiple conditions of its own mode/trial only.
 for(const run of index.runs){
  const errors=[], absent=[], refs=[];
  if(!['S','A','G','APP'].includes(run.mode)||!text(run.run)||runs.has(run.mode)){errors.push('モード重複/未識別');conflicts.add(run.mode);}
  if(run.candidateCommit!==index.candidateCommit||run.candidate!==index.candidate||!match(run.host,card.daw)||!match(run.os,card.os)||!match(run.wrapper,card.format)||run.rate!==index.rate||run.buffer!==index.buffer)errors.push('候補/DAW/形式/率/Buffer不一致');
  if(!validTime(run.time)||Date.parse(run.time)<Date.parse(index.startedAt))errors.push('当回時刻不一致');
  let raw, csv, checked, exact, observed={};
  const take=(ref,kind)=>{
   if(!ref){absent.push(kind+'なし');return undefined}
   try{const b=read(root,ref.path),h=sha(b);if(!hash(ref.sha256)||ref.sha256!==h)throw Error('SHA不一致');
    const key=kind==='観測記録'?'observation':kind==='保存原本'?'raw':'csv';
    const previous=artifacts.get(h);
    if(previous&&(previous.mode!==run.mode||previous.run!==run.run||previous.kind!==key)){conflicts.add(previous.mode);conflicts.add(run.mode);errors.push('別試行/モード/用途への原本流用')}
    artifacts.set(h,{mode:run.mode,run:run.run,kind:key});refs.push({path:ref.path,sha256:h,kind});return b;
   }catch(e){errors.push(kind+': '+ref.path+' '+e.message);return undefined}
  };
  const ob=take(run.observation,'観測記録');
  if(ob)try{
   const o=json(ob);
   if(o.run!==run.run||o.mode!==run.mode||o.candidateCommit!==index.candidateCommit||o.time!==run.time)throw Error('別試行の観測');
   observed=o.facts??{};
  }catch(e){errors.push('観測記録 '+e.message)}
  if(run.mode!=='APP'){
   raw=take(run.raw,'保存原本'); if(run.mode==='A')csv=take(run.csv,'CSV');
   if(raw)try{
    const j=json(raw),c=j.context??j;
    if(c.hypha_version!==index.candidate||!match(c.host??c.daw,card.daw)||!match(c.os,card.os)||!match(c.wrapper,card.format)||(c.sample_rate??c.sample_rate_hz)!==index.rate||c.buffer_frames!==index.buffer)throw Error('保存原本の候補/DAW/形式/率/Buffer不一致');
    if(run.mode==='A'&&String(c.run)!==run.run)throw Error('AUTO run不一致');
    if(run.mode!=='A'&&(!pos(j.measured_at_unix_ms)||j.measured_at_unix_ms!==Date.parse(run.time)))throw Error('保存原本の時刻不一致');
    checked=audit(raw,csv,{mode:run.mode,candidateCommit:index.candidateCommit,wrapper:label(card.format)},{candidateCommit:run.candidateCommit,rawSha256:run.raw.sha256});
    if(checked.all?.state==='contradiction')throw Error(checked.all.why);
    exact=checkMeasure(raw,csv,run.standard);
    if(exact.status==='FAIL')throw Error(exact.differences.join('; '));
   }catch(e){errors.push('保存原本 '+run.raw.path+' '+e.message)}
  }
  if(errors.length)mixed.push({run:run.run,files:refs.map(f=>f.path),errors});
  runs.set(run.mode,{run,errors,absent,refs,checked,exact,observed});
 }
 for(const stage of card.stages)for(const row of stage.rows){
  const r=runs.get(stage.mode), key=row.id.split('-').at(-1),need=[],fail=[];
  const fact=(k,p)=>{if(!r||!has(r.observed,k))need.push(k);else if(!p(r.observed[k]))fail.push(k)};
  const yes=k=>fact(k,x=>x===true);
  const name=k=>fact(k,text);
  const raw=()=>{if(!r?.checked?.f)need.push('保存原本');};
  if(r){fail.push(...r.errors);if(conflicts.has(stage.mode))fail.push('原本/モード重複');if(!r.refs.some(f=>f.kind==='観測記録'))need.push('独立観測記録');}
  else need.push('当回記録');
  if(stage.mode==='APP'){
   if(!r?.refs.some(f=>f.kind==='観測記録'))need.push('独立観測記録');
   if(key==='1'){yes('preLoaded');yes('postLoaded');yes('comparisonMenu');}
   if(key==='2'){name('selectedApp');yes('selectedRoleMatches');}
   if(key==='3'){name('selectedApp');fact('outputApp',x=>text(x)&&x===r.observed.selectedApp);yes('independentOutput');}
   if(key==='4'){name('beforeApp');fact('afterApp',x=>text(x)&&x===r.observed.beforeApp);fact('correctionDb',number);yes('sameAppMatchedAudio');yes('independentOutput');}
   if(key==='5'){name('beforeApp');fact('afterApp',x=>text(x)&&x!==r.observed.beforeApp);fact('outputApp',x=>text(x)&&x===r.observed.afterApp);yes('independentOutput');}
   if(key==='6'){name('beforeApp');fact('afterApp',x=>text(x)&&x===r.observed.beforeApp);yes('comparisonStatePreserved');yes('sameOutputAudio');yes('independentOutput');}
   if(key==='7'){yes('dawOutput');yes('noAppOutput');yes('independentOutput');}
   if(key==='8'){yes('normalDawScreen');yes('dawOutput');yes('noAppOutput');yes('independentOutput');}
   if(key==='9'){fact('staleCNotice',x=>x===false);fact('staleInitialBadge',x=>x===false);yes('candidateScreen');}
  }else{
   if(key.endsWith('1')){yes('ordinaryEntry');yes('started');fact('materialSha256',hash);if(stage.mode!=='S')yes('transportStopped');}
   if(key.endsWith('2')){raw();yes('sameTrialPrePost');yes('intervalAndUnits');if(r?.checked?.f&&(!r.checked.f.complete||stage.mode==='A'&&r.checked.f.measured===0))fail.push('完走または実測値未達');if(stage.mode==='A'&&r?.exact?.status!=='PASS')need.push('AUTOの完全なCSV照合');}
   if(key.endsWith('3')){raw();yes('ordinarySave');yes('handoffFolderConfirmed');fact('savedSha256',x=>x===r?.checked?.actual?.hash);if(stage.mode==='A'&&r?.exact?.status!=='PASS')need.push('AUTOの完全なCSV照合');}
   if(key.endsWith('4')){raw();yes('ordinaryLens');if(!r?.observed.lens)need.push('Lensの独立原本照合');else if(r.checked){const o=compareLensObservation(r.checked,r.observed.lens);if(o.state==='contradiction')fail.push(o.why);else if(o.state!=='file_facts_only')need.push(o.why);}}
  }
  if(!has(steps,key))fail.push('未知の行条件');
  const state=fail.length?'満たさない':need.length?'材料が足りない':'満たした（証拠条件のみ・主管確認要）';
  results.push({row:row.row,id:row.id,state,missing:[...new Set([...fail,...need])],next:steps[key]??row.next,candidate:index.candidate,commit:index.candidateCommit,run:r?.run.run??null,time:r?.run.time??null,files:r?.refs??[],values:r?.checked?.f??null,releaseGrade:'not_assessed'});
 }
 // A bystander file is never selected implicitly. Listing it makes mixed folders visible.
 const attached=new Set([...runs.values()].flatMap(r=>r.refs.map(f=>f.path)));
 const unused=readdirSync(root,{withFileTypes:true}).filter(e=>e.isFile()&&/\.(hyphameasure|csv)$/i.test(e.name)&&!attached.has(e.name)).map(e=>e.name);
 return {cardIdentity,results,mixed,unused,remaining:results.filter(x=>!x.state.startsWith('満たした')).map(x=>({row:x.row,id:x.id,next:x.next})),releaseGrade:'not_assessed'};
}
export function cardTsv(report){
 const fields=['row','id','state','candidate','commit','run','time','sha256','values','missing','next'];
 const cell=x=>String(x??'').replace(/[\t\r\n]/g,' ').replace(/^[=+@-]/,"'$&");
 return [fields.join('\t'),...report.results.map(r=>[r.row,r.id,r.state,r.candidate,r.commit,r.run,r.time,r.files.map(f=>f.sha256).join(';'),JSON.stringify(r.values),r.missing.join(';'),r.next].map(cell).join('\t'))].join('\n')+'\n';
}
if(process.argv[1]&&import.meta.url===pathToFileURL(realpathSync(process.argv[1])).href){
 const [cardPath,root,fmt]=process.argv.slice(2);
 const result=verifyCard(json(readFileSync(cardPath)),root,json(read(realpathSync(root),'card-index.json')));
 process.stdout.write(fmt==='--tsv'?cardTsv(result):JSON.stringify(result,null,2)+'\n');
}

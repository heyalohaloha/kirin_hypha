import {createHash} from 'node:crypto';
import {lstatSync, readFileSync, realpathSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';

// Draft-only recipient. The independent reviewer supplies the expected source
// and digest of the actual supervisor approval; nothing writes to the worktree.
const hash = bytes => createHash('sha256').update(bytes).digest('hex');
const hex = (x,n) => typeof x==='string' && x.length===n && /^[a-f0-9]+$/.test(x);
const positive = n => Number.isSafeInteger(n) && n>0;
const textPin = s => typeof s==='string' && /^[A-Za-z0-9 ._()+-]{1,64}$/u.test(s);
const families = [
 ['macOS','AU','REAPER','Reaper',/^REAPER$/i], ['macOS','VST3','REAPER','Reaper',/^REAPER$/i],
 ['macOS','VST3','Cubase','Cubase',/^Cubase(?: ?[1-9][0-9]*(?:\.[0-9]+)*)?$/i],
 ['macOS','AU','Studio Pro','StudioPro',/^Studio (?:One|Pro)$/i],
 ['macOS','VST3','Studio Pro','StudioPro',/^Studio (?:One|Pro)$/i],
 ['macOS','AAX','Pro Tools','ProTools',/^(?:ProTools|Pro Tools)(?: Developer)?$/i],
 ['macOS','VST3','Ableton Live','AbletonLive',/^Live$/u],
 ['macOS','VST3','Bitwig','Bitwig',/^(?:BitwigPluginHost-|BitwigAudioEngine-)[A-Za-z0-9-]+$/u],
 ['Windows','VST3','REAPER','Reaper',/^reaper(?:64)?$/i],
 ['Windows','VST3','Cubase','Cubase',/^Cubase(?: ?[1-9][0-9]*(?:\.[0-9]+)*)?$/i],
 ['Windows','VST3','Sonar/Cakewalk','Cakewalk',/^(?:Cakewalk(?: Sonar)?|Sonar)$/i],
 ['Windows','VST3','Studio Pro','StudioPro',/^Studio (?:One|Pro)$/i],
 ['Windows','AAX','Pro Tools','ProTools',/^(?:ProTools|Pro Tools)(?: Developer)?$/i],
];
const wrapperNo={AU:1,VST3:2,AAX:3};
const diskRelative=/^accept\/REAL_[0-9]+\/U07\/[A-Za-z0-9_-]+\/SUPERVISOR-JUDGE\.json$/u;
const stageNeed=['native-binaries','host-format','initial-quiet','pre-write','post-capture',
 'released-quiet','save-readback','positive-controls','repeatability'];
const essential=['A.f32','B.f32','M.f32','callbacks.csv'];
const sameHost=(a,b)=>['os_build','architecture','executable','host_version','wrapper','rate_hz',
 'buffer_frames','frames','channels','precision'].every(k=>a?.[k]===b?.[k]);
const check=(verdict, msg)=>{ if(!verdict) throw Error(msg); };
function exactFileName(base, subpath) {
 const root=path.resolve(base), f=path.join(root,subpath);
 check(realpathSync(root)===root && realpathSync(f)===f && lstatSync(f).isFile(),'indirect or absent proof');
 return f;
}
function parse(bytes) { return JSON.parse(bytes.toString('utf8').replace(/^\uFEFF/,'')); }
function checkFormat(format) {
 const mac=/^macOS [0-9]{2}[A-Z][0-9]+[a-z]?$/u.test(format?.os_build);
 const win=/^Windows [0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$/u.test(format?.os_build);
 check(mac||win,'OS build missing');
 check(mac?['x86_64','arm64'].includes(format?.architecture):['x86_64'].includes(format?.architecture),'architecture missing');
 check(textPin(format?.executable)&&textPin(format?.host_version),'host identity missing');
 check(positive(format?.rate_hz)&&format.rate_hz>=8000&&format.rate_hz<=384000&&positive(format?.frames)&&format.frames<=4096
   &&positive(format?.buffer_frames)&&format.buffer_frames<=4096&&[1,2].includes(format?.channels)
   &&[32,64].includes(format?.precision),'host format missing');
 return mac?'macOS':'Windows';
}
export function proposal({root,judgment,judgmentSha,expectedCommit}) {
 check(hex(expectedCommit,40)&&hex(judgmentSha,64)&&diskRelative.test(judgment),'unpinned approval argument');
 const verdictBytes=readFileSync(exactFileName(root,judgment));
 check(hash(verdictBytes)===judgmentSha,'supervisor receipt digest mismatch');
 const d=parse(verdictBytes);
 check(d.schema==='kirin-u07-family-approval-v1'&&d.decision==='approved'&&d.commit===expectedCommit
   &&textPin(d.approved_by)&&typeof d.approved_at==='string'&&Number.isFinite(Date.parse(d.approved_at)),'no matching signed-off decision');
 const os=checkFormat(d.format);
 const spec=families.find(([on,wrapper,host,_,exact]) => on===os && host===d.family
   && wrapper===d.wrapper && exact.test(d.format.executable));
 check(spec&&d.format.wrapper===wrapperNo[d.wrapper],'DAW/format mismatch');
 check(stageNeed.every(stage=>d.gates?.[stage]==='pass')&&Object.keys(d.gates).length===stageNeed.length,'incomplete gates');
 check(Array.isArray(d.trials)&&d.trials.length===7&&Number.isFinite(d.peak_dbfs)
   &&d.peak_dbfs>=-20&&d.peak_dbfs<=0,'invalid seven-stage series');
 const base=path.resolve(root,path.dirname(judgment)); const read=rel=>readFileSync(exactFileName(base,rel));
 const ids=new Set(); let series=null;
 for (const [index,record] of d.trials.entries()) {
   check(/^[A-Za-z0-9][A-Za-z0-9_-]{0,95}$/u.test(record?.folder ?? '') && hex(record.evidence_sha256,64)
     && !ids.has(record.folder),'invalid or duplicate trial');
   ids.add(record.folder); const blob=read(record.folder+'/evidence.json');
   check(hash(blob)===record.evidence_sha256,'trial receipt mismatch'); const e=parse(blob);
   const stage=index+1, rank=[-60,-40,-20,d.peak_dbfs][index] ?? d.peak_dbfs;
   const current=[e.process,e.plan,e.pair_generation].join('/');
   if(series===null) series=current;
   check(e.commit===expectedCommit&&e.source==='clean source'&&e.interrupted===false
     &&e.trial===record.folder&&e.stage===stage&&positive(e.process)&&positive(e.plan)&&positive(e.run)
     &&typeof e.pair_generation==='string'&&/^[1-9][0-9]*$/.test(e.pair_generation)&&current===series
     &&e.status===(stage===7?'series captured, review required':'take captured')
     &&e.kind===(stage<=4?'safety':'repeat')&&e.peak_dbfs===rank
     &&positive(e.pressed_ns)&&positive(e.released_ns)&&e.released_ns>e.pressed_ns
     &&e.buffer_source==='operator-confirmed DAW setting'
     &&['pre','post','tap_a','tap_b'].every(k=>sameHost(e[k],d.format)),'not a comparable completed attempt');
   for (const f of essential) {
     const part=read(record.folder+'/'+f);
     check(part.length>0&&hash(part)===e[f+'_sha256'],'missing or mismatched trial artefact');
     if(f==='callbacks.csv') {
       const seen=new Set(part.toString('utf8').split(/\r?\n/).slice(1).map(s=>s.split(',')[0]));
       check(seen.has('1')&&seen.has('6'),'missing observed PRE or POST');
     }
   }
 }
 const wrap=d.wrapper==='AAX'?'Aax':d.wrapper==='AU'?'Au':'Vst3';
 return {
    status:'review-draft-only',
    scope:{family:spec[3],wrapper:wrap,osBuild:d.format.os_build,processArchitecture:d.format.architecture,
      executable:d.format.executable,hostVersion:d.format.host_version},
    approval:{file:judgment,sha256:judgmentSha,commit:expectedCommit},
    rustSource: `ApprovedFamily {
    family: HostFamily::${spec[3]},
    wrapper: Wrapper::${wrap},
    exact_scope: Some(ExactHost { os_build: ${JSON.stringify(d.format.os_build)},
        process_architecture: ${JSON.stringify(d.format.architecture)},
        executable: ${JSON.stringify(d.format.executable)},
        version: ${JSON.stringify(d.format.host_version)} }),
    u07_evidence: ${JSON.stringify(judgment)},
    u07_sha256: ${JSON.stringify(judgmentSha)},
}`,
    manualEn:`- ${d.family} / ${d.wrapper}, ${d.format.os_build} (${d.format.architecture})`,
    manualJa:`- ${d.family} / ${d.wrapper}、${d.format.os_build}（${d.format.architecture}）`,
    automationTrace:'auto-admission.tsv is diagnostic only: not identity-, stage- or revision-complete'
 };
}
if(process.argv[1] && path.resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
 try { const [root,judgment,judgmentSha,expectedCommit]=process.argv.slice(2);
       console.log(JSON.stringify(proposal({root,judgment,judgmentSha,expectedCommit}),null,2)); }
 catch(error) { console.error('U07 promotion draft rejected:',error.message);process.exitCode=1; }
}

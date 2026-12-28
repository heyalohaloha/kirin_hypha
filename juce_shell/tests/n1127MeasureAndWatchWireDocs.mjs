import fs from 'node:fs'; import path from 'node:path';
const F = f=>fs.readFileSync(path.join(process.argv[2]||'.',f),'utf8');
let n=0,fail=[]; const check=(name,ok)=>{++n;if(!ok)fail.push(name)};

const d=F('docs/hypha_watch_link_v1.md'),j=F('docs/manual/u07q/vu-large-callback-writer-contract.ja.md'),
m=F('crates/kirin_measure/src/measure_export.rs'),s=F('crates/kirin_measure/src/measure_export_local_io.rs'),
a=F('crates/kirin_measure/src/measure_auto_file.rs')+F('crates/kirin_measure/src/measure_auto_file_encode.rs'),v=F('crates/kirin_measure/src/watch_link/fast_vu.rs'),
w=F('crates/kirin_measure/src/watch_link/fast_vu_v2_contract.rs'),q=F('juce_shell/src/HyphaVu49SampleCheckpoints.h');
const columns=[...a.matchAll(/"([a-z_,]+)\\r\\n"/g)].map(t=>t[1]).find(t=>t.startsWith('value,spread,basis'));
const csv=a.match(/"(identity,ordinal,plan,[\w,]+)"/)?.[1]+columns;
check('csv25',csv.split(',').length===25&&d.includes(csv)&&d.includes('spread,basis,curve')&&d.includes('empty fields; an unsampled plan row'));
const doc=m.split('pub struct MeasureDocument {')[1].split('}')[0];
check('v1key17',[...doc.matchAll(/pub (\w+):/g)].length===17&&d.includes('schema_version: 1')&&d.includes('post_instance_id, pair_name, source, condition_name'));
check('sound-units',s.includes('"pre_lufs_m"')&&s.includes('"delta_lu"')&&d.includes('wire unit `LUFS` (displayed `LUFS-M`)')&&d.includes('POST minus PRE'));
check('v2-missing',a.includes('schema: "hypha.auto.v2"')&&d.includes('schema: "hypha.auto.v2"')&&d.includes('nullable metric/bin values'));
check('mono-different',v.includes('(channels == 2).then_some(r)')&&w.includes('needle[1] == 0 && needle[3] == 0')&&j.includes('49点と別終点の右位置・右速度ともゼロ'));
check('v2-quantization',q.includes('* 10000.0')&&q.includes('* 100.0')&&d.includes('1/10000 calibrated')&&d.includes('divide the encoded velocity by 100'));
check('writer-reader-distinct',w.includes('generation == self.generation && self.history.is_some()')&&d.includes('reader tolerance')&&j.includes('送り手は同じ世代のready後にwaitingを出しません'));
check('unsupported-independent-proof',w.includes('witness.scope != scope')&&w.includes('"host-presentation"')&&d.includes('actual display'));
console.log(JSON.stringify({n,fail})); process.exitCode = fail.length ? 1 : 0;

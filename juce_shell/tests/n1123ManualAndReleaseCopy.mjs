import fs from 'node:fs'; import path from 'node:path';
const F = f=>fs.readFileSync(path.join(process.argv[2]||'.',f),'utf8');
let n=0,fail=[]; const check=(name,ok)=>{++n;if(!ok)fail.push(name)};

const j=F('docs/manual/measure_stopped.ja.md'),e=F('docs/manual/measure_stopped.md'),s=F('docs/manual/screen_and_keys.md'),r=F('README.md'),
n0=F('docs/release/1.1.60-notes-draft.md'), w=F('docs/release/1.1.60-site-copy.md'),m=F('docs/release/1.1.60-daw-feature-evidence.md');
check('logic-anchor',/<a id="logic"><\/a>\n### Logic Pro（AU）/.test(j)&&/<a id="logic"><\/a>\n### Logic Pro \(AU\)/.test(e));
check('release-label',j.includes('「Kirin OS で開く」')&&e.includes('**Open in Kirin OS**')&&s.includes('「Kirin OS で開く」'));
check('correct-file',j.includes('測定結果（.hyphameasure）と同名のCSV')&&e.includes('A blank CSV value means not measured, not zero')&&s.includes('Missing values are blank in the CSV, not zero'));
check('stopped-start-scope',r.includes('Rows marked Checking are not yet counted as supported')&&n0.includes('Pro Tools (AAX) on Mac is still being checked')&&n0.includes('MacのPro Tools（AAX）は確認中です')&&w.includes('Pro Tools (AAX) on Mac is still being checked')&&w.includes('MacのPro Tools（AAX）は確認中です'));
check('blind-boundary',r.includes('Recovery guidance may name an endpoint')&&n0.includes('REVEAL shows their assignments')&&n0.includes('REVEALで割り当てを見せます'));
check('legacy-only',!n0.includes('identifies the active Record status')&&!n0.includes('記録の開始は「記録中」')&&m.includes('旧Recordの読戻し（新規開始なし）'));
check('existing-safety',j.includes('画面を閉じただけでは測定音が止まったとは判断できません')&&e.includes('Closing the editor is not a confirmation')&&s.includes('A completed save, or an offered **Open in Kirin OS** button, does not confirm'));
console.log(JSON.stringify({n,fail})); process.exitCode = fail.length ? 1 : 0;

// Source-only CI check for explicit UI label contracts, not a native rendering test.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const ROOT=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const rules=[
 {source:'juce_shell/src/HyphaReferenceAppEntry.h',snippet:'? "Close" : "Compare menu")', docs:['reference.md','reference.ja.md'], forbidden:/\*\*(?:Compare menu|比較メニュー) ▾/},
 {source:'juce_shell/src/HyphaJapaneseReference.cpp',snippet:'{ "Compare menu", u8"比較メニュー" }', docs:['reference.md','watched_level_after_stop.ja.md'], forbidden:/\*\*(?:Compare menu|比較メニュー) ▾/},
 {source:'juce_shell/src/HyphaReferenceAppButtonText.h',snippet:'"Choose APP"', docs:['reference.md'], required:'**Choose APP**'},
 {source:'juce_shell/src/HyphaJapaneseReference.cpp',snippet:'{ "Choose APP", u8"APP を選択" }', docs:['reference.ja.md'], required:'**APP を選択**'},
 {source:'juce_shell/src/HyphaJapaneseReference.cpp',snippet:'{ "App selected. Press the app button to start comparing.", u8"アプリを選択しました。アプリ側のボタンを押すと比較を開始します。" }', docs:['reference.ja.md'], required:'「アプリを選択しました。アプリ側のボタンを押すと比較を開始します。」'},
 {source:'juce_shell/src/HyphaJapaneseReference.cpp',snippet:'{ "Checking %1 output", u8"%1 の出力を確認中" }', docs:['reference.ja.md'], required:'「［アプリ名］ の出力を確認中」'},
 {source:'juce_shell/src/HyphaJapaneseReference.cpp',snippet:'{ "No eligible app was listed. Open an app on this computer and press APP again.", u8"選択できるアプリが表示されませんでした。この端末でアプリを開き、APPを押します。" }', docs:['reference.ja.md'], required:'**選択できるアプリが表示されませんでした。この端末でアプリを開き、APPを押します。**'},
 {source:'juce_shell/src/HyphaCompareMenuItems.h',snippet:'hypha::i18n::tr ("Match levels")', docs:['reference.md'], required:'**Compare menu → Match levels**'},
 {source:'juce_shell/src/measure/SignalResultPainter.cpp',snippet:'const auto title = i18n::tr ("PRE to POST time")', docs:['observation_domains.md','screen_and_keys.md'], forbidden:/\*\*PROCESSING LOAD\*\*/, required:'detail titled **PRE to POST time**'},
 {source:'juce_shell/src/HyphaSpectrumChromePainter.cpp',snippet:'return "PREPARING ANALYSIS"', docs:['screen_and_keys.md'], required:'**PREPARING ANALYSIS**', forbidden:/\*\*Preparing analysis\*\*/},
 {source:'juce_shell/src/HyphaSpectrumChromePainter.cpp',snippet:'juce::String ("ANALYSIS DATA UNAVAILABLE")', docs:['screen_and_keys.md'], required:'**ANALYSIS DATA UNAVAILABLE**', forbidden:/\*\*Analysis data unavailable\*\*/},
 {source:'juce_shell/src/HyphaJapaneseObservatory.cpp',snippet:'{ "Saved MEASURE view is missing or invalid. Showing the default.", u8"前回のMEASURE表示を読み戻せないため、初期表示です。" }', docs:['watched_level_after_stop.ja.md'], required:'**前回のMEASURE表示を読み戻せないため、初期表示です。**'},
 {source:'juce_shell/src/PluginEditorOperations.cpp',snippet:'"Saved MEASURE view is missing or invalid. Showing the default."', docs:['observation_domains.md'], required:'**Saved MEASURE view is missing or invalid. Showing the default.**'},
 {source:'juce_shell/src/HyphaJapaneseObservatory.cpp',snippet:'{ "Choose PRE for this restored project or preset.", u8"このプロジェクトまたはプリセットで使用するPREを選択します。" }', docs:['watched_level_after_stop.ja.md'], required:'**このプロジェクトまたはプリセットで使用するPREを選択します。**'},
 {source:'juce_shell/src/HyphaJapaneseObservatory.cpp',snippet:'{ "Could not verify the save. Check the chosen folder before saving again.", u8"保存を確認できませんでした。保存し直す前に、選択したフォルダを確認します。" }', docs:['watched_level_after_stop.ja.md'], required:'**保存を確認できませんでした。保存し直す前に、選択したフォルダを確認します。**'},
 {source:'juce_shell/src/HyphaJapaneseObservatory.cpp',snippet:'{ "Open in Kirin OS", u8"Kirin OS で開く" }', docs:['live_compare.md','observation_domains.md'], forbidden:/「Kirin OSで開く」/, required:'「Kirin OS で開く」'},
 {source:'juce_shell/src/HyphaMeasureSaveSheet.h',snippet:'HyphaTextButton save { "Save result" }, choose { "Change location..." }, cancel { "Cancel" }', docs:['screen_and_keys.md'], required:'**Change location...**'},
 {source:'juce_shell/src/HyphaJapaneseObservatory.cpp',snippet:'{ "Change location...", u8"保存先を変更…" }', docs:['watched_level_after_stop.ja.md'], required:'**保存先を変更…**'},
 {source:'juce_shell/src/HyphaMeasureSaveSheet.h',snippet:'"Save result"', docs:['measure_stopped.md'], forbidden:/\*\*Save Result\*\*/},
 {source:'juce_shell/src/measure/AutoComparisonEditor.h',snippet:'menu.addItem (pin, tr ("Keep this AUTO result as A"))', docs:['measure_stopped.md'], required:'**Keep this AUTO result as A**'},
 {source:'juce_shell/src/measure/AutoComparisonEditor.h',snippet:'menu.addItem (compare, tr ("Compare AUTO results"))', docs:['measure_stopped.md'], required:'**Compare AUTO results**'},
 {source:'juce_shell/src/HyphaJapaneseMeasureStops.cpp',snippet:'{ "Keep this AUTO result as A", u8"このAUTO結果をAに保持" }', docs:['measure_stopped.ja.md'], required:'**このAUTO結果をAに保持**'},
 {source:'juce_shell/src/HyphaJapaneseAnalysis.cpp',snippet:'{ "PRE to POST time", u8"PRE→POSTの時間" }', docs:['observation_domains.ja.md'], required:'**PRE→POSTの時間**'},
];
const sequence=text=>[...text.matchAll(/^(\d+)\.\s/gm)].map(m=>Number(m[1]));
export function auditManualLabels(root=ROOT){
 const errors=[];
 const read=rel=>fs.readFileSync(path.join(root,rel),'utf8');
 for(const rule of rules){
   if(!read(rule.source).includes(rule.snippet))errors.push('Source label contract changed: '+rule.source);
   for(const doc of rule.docs){
     const text=read('docs/manual/'+doc);
     if(rule.forbidden?.test(text))errors.push('Obsolete literal: '+doc);
     if(rule.required && !text.includes(rule.required))errors.push('Missing exact UI label: '+doc+' / '+rule.required);
   }
 }
 const en=read('docs/manual/reference.md').split('## Compare your mix with another app')[1]?.split('Hypha raises or lowers')[0]||'';
 const ja=read('docs/manual/reference.ja.md').split('今回の比較で')[0];
 if(sequence(en).join(',')!=='1,2,3,4,5,6'||sequence(ja).join(',')!=='1,2,3,4,5,6')errors.push('APP six-step order differs');
 const enStopped=read('docs/manual/measure_stopped.md'),jaStopped=read('docs/manual/measure_stopped.ja.md');
 const order=(text,headings)=>headings.every((x,i)=>text.indexOf(x)>=0&&(i===0||text.indexOf(x)>text.indexOf(headings[i-1])));
 if(!order(enStopped,['## Start from POST','## SIGNAL test signal plan','## Windows VST3: what to record when a check fails','## Logic Pro (AU)'])||
    !order(jaStopped,['## POSTから始める','## SIGNALの試験音の計画','## Windows VST3で問題が出たとき','## Logic Pro（AU）']))errors.push('Stopped manual order differs');
 for(const [stem,count] of [['reference',20],['installation',9],['live_compare',13],['pairing',4],['screen_and_keys',4],['measure_stopped',19]]){
   const a=sequence(read('docs/manual/'+stem+'.md')),b=sequence(read('docs/manual/'+stem+'.ja.md'));
   if(a.length!==count||b.length!==count||a.join(',')!==b.join(','))errors.push('Numbered procedure parity: '+stem);
 }
 const manualRoot=path.join(root,'docs/manual');
 const walk=dir=>fs.readdirSync(dir,{withFileTypes:true}).flatMap(e=>e.isDirectory()?walk(path.join(dir,e.name)):e.isFile()&&e.name.endsWith('.md')?[path.join(dir,e.name)]:[]);
 for(const file of walk(manualRoot)){
   const text=fs.readFileSync(file,'utf8');
   if(/(?:\*\*Keep\*\*|「Keep」|\x60Keep\x60|\*\*くわしい\*\*|「くわしい」)/.test(text))errors.push('Obsolete button label: '+path.relative(manualRoot,file));
   // A deliberate "does not use" note in the build manual is not an active old-store workflow.
 }
 return errors;
}
if(process.argv[1]&&fs.realpathSync(process.argv[1])===fs.realpathSync(fileURLToPath(import.meta.url))){
 const errors=auditManualLabels();
 for(const issue of errors)console.error(issue);
 console.log('manual UI label contract: '+(errors.length?errors.length+' mismatch(es)':'PASS'));
 process.exitCode=errors.length?1:0;
}

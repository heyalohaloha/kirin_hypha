import assert from 'node:assert/strict'
import {existsSync, readdirSync} from 'node:fs';import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import path from 'node:path'
import {test} from 'node:test'
const root=process.env.MEASURE_BACKUP_TEST_ROOT ?? process.cwd()
const src=(f)=>readFileSync(path.join(root,f),'utf8')
const cpp=(f)=>src('juce_shell/src/'+f)
test('before red: the ordinary POST timer captures a terminal backup even without an editor',()=>{
  const proc=cpp('PluginProcessorService.cpp')
  assert.match(proc,/serviceProductSignal\(\);[\s\S]{0,95}serviceAutoResultBackup\(\);/)
  const service=cpp('MeasureAutoBackupService.h')
  assert.match(service,/role != Role::Post/)
  assert.match(service,/view\.autoObservedRun != view\.run \|\| ! needsSnapshot/)
  assert.match(service,/! autoResultContextCurrent \(true\)/)
  assert.match(service,/auto_copy_for_backup[\s\S]*?measureBackupWorker->submit/)
  assert.doesNotMatch(service,/processBlock|writeNewAuto|deleteFile|FileOutputStream/)
})
test('only exact, already-sealed AUTO bytes are copied; the explicit request still goes through pending',()=>{
  const r=src('crates/kirin_hypha_ffi/src/measure_display_auto_file.rs')
  assert.match(r,/fn prepare\b[\s\S]*?self\.encode_result\(\)[\s\S]*?self\.pending = Some/)
  const copy=r.match(/fn kirin_hypha_measure_auto_copy_for_backup[\s\S]*?\n}\n/)[0]
  assert.match(copy,/f\.token != token \|\| f\.run != run/)
  assert.match(copy,/f\.encode_result\(\)/)
  assert.doesNotMatch(copy,/pending|prepare\(|f\.take/)
  assert.match(r,/fn kirin_hypha_measure_auto_write[\s\S]*?f\.take\(id\)/)
})
test('both exact bytes are needed for a local recovery; approval to save does not discard original',()=>{
  const w=cpp('MeasureBackupWorker.h')
  assert.match(w,/rc == KIRIN_MEASURE_FILE_JSON_ONLY\) return Receipt::jsonOnly/)
  assert.match(w,/KIRIN_MEASURE_FILE_WRITTEN[\s\S]*?storage::writeText \(marker, proof \(data\)/)
  assert.match(w,/marker\.loadFileAsString\(\) != proof \(data\)/)
  const save=w.match(/else if \(job\.action == Action::recover\)[\s\S]*?done\.destination = job\.destination;/)[0]
  assert.match(save,/writeAutoAndReceipt/)
  assert.doesNotMatch(save,/erase \(|deleteFile/)
  assert.match(w,/if \(job\.action == Action::discard\)\s*\{\s*if \(heldElsewhere \(file, job\.tag, mine, job\.own\)\) return;[\s\S]*?done\.files = erase/)
})
test('another live instance keeps its backup to itself, and a saved result is not offered again',()=>{
  const w=cpp('MeasureBackupWorker.h')
  assert.match(w,/ChainOwner> \(ownerPath\)[\s\S]*?writeNewAuto/)
  assert.match(w,/offerable \(entries \(root, mine, job\.own\)\)/)
 assert.match(w,/Action::recover\)[\s\S]*?if \(\(savedMark \(file\)\.exists\(\) && copied\.count \(job\.tag\) == 0\)\s*\|\| heldElsewhere \(file, job\.tag, mine, job\.own\)\) return;/)
  assert.match(cpp('HyphaMeasureFileWorker.h'),/intent\.automatic && rc == KIRIN_MEASURE_FILE_WRITTEN\)\s+measure_backup::markSaved/)
  assert.match(cpp('MeasureBackupCatalogPolicy.h'),/! entry\.saved && ! entry\.held && ! entry\.unowned/)
})
test('scan, redelivery and discard are visible, scoped user choices; only a confirmed write gives the notice',()=>{
  const editor=cpp('MeasureBackupEditorService.h')
  assert.match(editor,/observatoryView\.autoPresented\(\) && ! informationBlockedByBlind/)
  assert.match(editor,/measureBackupMode == observatoryView\.measureFileModeGeneration\(\)/)
  assert.match(editor,/processorRef\.autoBackupWritten \(token\)[\s\S]*?showActionNotice \("Measurement backup saved"\)/)
  assert.match(editor,/if \(result == 2\)[\s\S]*?discard \(tag, safe->processorRef\.autoBackupTags\(\)\)/)
  assert.match(editor,/if \(result != 1\) return;[\s\S]*?chooser\.getResult\(\) == juce::File \{\}/)
  for (const k of ['Measurement backup saved','A previous measurement is available','Discard backup'])
    assert.ok(cpp('HyphaJapaneseMeasureStops.cpp').includes(k))
})
test('every window with buttons is the one Hypha dialog, and this one is translated and owned',()=>{
  const dir='juce_shell/src'
  const files=readdirSync(path.join(root,dir),{recursive:true}).map(String).filter(f=>/\.(h|cpp|mm)$/.test(f))
  const raw=/(new juce::AlertWindow|make_unique<juce::AlertWindow>) \(|juce::NativeMessageBox|juce::MessageBoxOptions|showMessageBox|AlertWindow::show/
  assert.deepEqual(files.filter(f=>raw.test(src(`${dir}/${f}`))),[])
  assert.deepEqual(files.filter(f=>/: private LookHolder, public juce::AlertWindow|public juce::AlertWindow/.test(src(`${dir}/${f}`))),['HyphaDialog.h'])
  assert.match(cpp('HyphaDialog.h'),/setLookAndFeel \(&look\);[\s\S]*?setAlwaysOnTop \(true\)/)
  const table=cpp('HyphaJapaneseMeasureStops.cpp')
  const said=[...cpp('MeasureBackupDialog.h').matchAll(/tr \("([^"]+)"\)/g)].map(m=>m[1])
  assert.equal(said.length,5)
  for (const text of said) assert.ok(table.includes(`{ "${text}", u8"`),text)
  const life=cpp('PluginEditorLifecycle.cpp')
  assert.match(life,/if \(!showing\)[\s\S]*?closeMeasureBackupDialog\(\);/)
  assert.match(cpp('MeasureBackupEditorService.h'),/dialog::ask \(\*measureBackupDialog, \*this, juce::ModalCallbackFunction::create \(/)
  // A question is asked in one place: inside Hypha's own window where it fits, so no other window covers it.
  assert.match(cpp('HyphaDialog.h'),/inline void ask \([\s\S]*?settleInside \(owner\);[\s\S]*?enterModalState \(true, answered, false\);/)
  assert.deepEqual(files.filter(f=>/enterModalState/.test(src(`${dir}/${f}`))&&/AlertWindow|dialog::/.test(src(`${dir}/${f}`))),['HyphaDialog.h'])
})

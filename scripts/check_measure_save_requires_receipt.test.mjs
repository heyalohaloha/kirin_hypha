import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const read = p => readFileSync(new URL(`../juce_shell/${p}`, import.meta.url), 'utf8');

test('positive save enums without an original writer receipt never show success or enable Open', () => {
  const open = read('src/HyphaMeasureOpen.h');
  const body = open.slice(open.indexOf('bool showForWrite ('), open.indexOf('bool complete ('));
  assert.match(body, /clear\(\);[\s\S]*?if \(! reportedSave \(result, automatic\) \|\| ! receipt.jsonDigest[\s\S]*?return false;/);
  assert.match(body, /savedContent = receipt.jsonDigest;[^\n]*\n\s*wasAuto = automatic;\s*setState \(State::saved\)/);
  assert.doesNotMatch(body, /sha256 \(path\)|fingerprint \(path/);
  assert.match(open, /file.isSymbolicLink\(\)[\s\S]*?size <= 0[\s\S]*?\*savedContent != \*current[\s\S]*?onOpen \(file, ticket\)/);
});
test('a claimed write without proof is distinct from a proven failure', () => {
  const editor = read('src/PluginEditorFeedback.cpp');
  assert.match(editor, /showForWrite \(done->code, intent.automatic, intent.destination, done->receipt\)[\s\S]*?else if \(! moved && hypha::measure_open::SavedResultNotice::reportedSave \(done->code, intent.automatic\)\)\s*showActionRefusal \(hypha::i18n::tr \(hypha::measure_open::SavedResultNotice::missingReceiptText\)\);\s*else if \(intent.sound\)/);
  const queue = editor.slice(editor.indexOf('const auto state = processorRef.freezeMeasureFile'), editor.indexOf('void KirinHyphaEditor::serviceMeasureFileWrite'));
  assert.match(queue, /measureFileWorker.submit[\s\S]*?return;/);
  assert.doesNotMatch(queue, /showForWrite|show.*Saved/);
  const completion = editor.slice(editor.indexOf('void KirinHyphaEditor::serviceMeasureFileWrite'));
  assert.match(completion, /take\(\)[\s\S]*?sameSettledTicket[\s\S]*?showForWrite/);
  const text = read('src/HyphaJapaneseObservatory.cpp');
  assert.match(text, /"Could not verify the save\. Check the chosen folder before saving again\.", u8"保存を確認できませんでした。/);
});
test('receipt is written only after full readback and durable installation; only original JSON can be opened', () => {
  const writer = read('src/HyphaMeasureLocalFile.h');
  assert.match(writer, /! exactStagedBytes[\s\S]*?! installWithoutReplace \(stage, file\)[\s\S]*?receipt->jsonDigest = digest/);
  assert.match(writer, /! stage \(a, json, n\) \|\| ! stage \(b, csv, m\)[\s\S]*?! installWithoutReplace \(a, file\)[\s\S]*?receipt->jsonDigest = digest[\s\S]*?installWithoutReplace \(b, table\)/);
  const open = read('src/HyphaMeasureOpen.h');
  assert.match(open, /const auto jsonOnly = automatic && result == KIRIN_MEASURE_FILE_JSON_ONLY;[\s\S]*?file = path;/);
  assert.doesNotMatch(open, /withFileExtension \("csv"\)/);
});

test('only complete I/O failure can recheck the path; never replace a partial AUTO success', () => {
  const worker = read('src/HyphaMeasureFileWorker.h');
  const completion = worker.split('done.code = rc != 0 ? rc : KIRIN_MEASURE_FILE_IO_FAILED;')[1]
    .split('terminal.emplace')[0];
  assert.match(completion, /if \(done.code == KIRIN_MEASURE_FILE_IO_FAILED\)\s*\{\s*if \(done.intent.sound\)\s*done.occupied = path.exists\(\) \|\| path.isSymbolicLink\(\);\s*else[\s\S]*?done.destinationIssue = explicitResultDestinationIssue \(path, done.intent.automatic\);/);
  assert.doesNotMatch(completion, /KIRIN_MEASURE_FILE_JSON_ONLY|writeAutoAndReceipt|writeResultAndReceipt/);
});


test("same project display names do not authorize a different PRE during re-pairing", () => {
    { const x=readFileSync(new URL("../crates/kirin_hypha_ffi/src/pair_binding.rs",import.meta.url),"utf8"); for (const s of ["self.transition.try_lock().ok()?", "generation: before.0", "pre_instance_id: pre.instance_id", "Human names and host-specific context are deliberately absent"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["const bool differentInstance", "const bool differentProject", "restoredPairInstanceId.clear()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/CandidateCompareMenu.h",import.meta.url),"utf8"); for (const s of ["restoreOrPairTicket()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/measure/MeasureActions.h",import.meta.url),"utf8")+readFileSync(new URL("../juce_shell/src/measure/MeasurePathPresentation.inc",import.meta.url),"utf8"); for (const s of ["\"BLOCKED PAIR\""]) assert.ok(x.includes(s), s); }
});

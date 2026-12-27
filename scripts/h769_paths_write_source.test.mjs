import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const r=n=>fs.readFileSync('juce_shell/src/'+n,'utf8');
test('publication exceptions cannot assert no file exists; receipt resets for every explicit attempt',()=>{
 const s=r('HyphaMeasureLocalFile.h'),w=r('HyphaMeasureFileWorker.h'),f=r('PluginEditorFeedback.cpp');
 assert.match(s,/bool publicationUncertain \{\}/);
 assert.equal((s.match(/publicationUncertain = false/g)||[]).length,2);
 assert.equal((s.match(/publicationUncertain = true/g)||[]).length,2);
 assert.match(w,/catch \(\.\.\.\)[\s\S]*done.receipt.publicationUncertain = true/);
 assert.match(f,/if \(done->receipt.publicationUncertain\)[\s\S]*missingReceiptText[\s\S]*return;/);
});
test('one definite recovery action and partial JSON preserved without false CSV closure',()=>{
 const s=r('HyphaMeasureLocalFile.h'),n=r('HyphaMeasureOpen.h');
 assert.match(s,/Choose another writable folder with free space\./);
 assert.doesNotMatch(s,/Check folder access and free space, then choose another folder or name/);
 assert.match(n,/receipt.publicationUncertain/);
 assert.match(n,/Press Save result to save both/);
});
test('automatic backup failure is not silently treated as recoverable or retried',()=>{
 const service=r('MeasureAutoBackupService.h'),members=r('MeasureProcessorMembers.h'),pub=r('MeasureProcessorFileExports.h'),ui=r('MeasureBackupEditorService.h');
 assert.match(members,/measureBackupFailed/);
 assert.match(service,/else measureBackupFailed = done->token/);
 assert.match(service,/! copied[\s\S]*measureBackupFailed = view.fileToken/);
 assert.match(pub,/autoBackupFailed[\s\S]*measureBackupFailed == token/);
 assert.match(ui,/processorRef.autoBackupFailed \(token\)[\s\S]*Measurement backup could not be confirmed/);
});
test('recovery write failure with uncertain publication keeps original backup and directs destination check',()=>{
 const w=r('MeasureBackupWorker.h'),ui=r('MeasureBackupEditorService.h');
 assert.match(w,/catch \(\.\.\.\) \{[\s\S]*done.check.publicationUncertain = true/);
 assert.match(ui,/if \(done->check.publicationUncertain\)[\s\S]*missingReceiptText/);
 assert.match(w,/done.destination = job.destination;/);
});

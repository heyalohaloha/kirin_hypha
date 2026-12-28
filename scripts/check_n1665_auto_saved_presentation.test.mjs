import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const src = p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('only the existing completed ordinary JSON and CSV receipt may set the current AUTO badge',()=>{
  const f=src('PluginEditorFeedback.cpp');
  const entry=f.split('void KirinHyphaEditor::serviceMeasureFileWrite()')[1];
  assert.match(entry,/if \(! moved && measureSavedNotice\.showForWrite \(done->code, intent\.automatic, intent\.destination, done->receipt\)\)\s+\{\s+if \(done->code == KIRIN_MEASURE_FILE_WRITTEN\) noteMeasureFileSaved \(intent\);/);
  // A write that ended while another tab was open is the same proven write.
  assert.match(entry,/if \(moved && done->code == KIRIN_MEASURE_FILE_WRITTEN && ! done->receipt\.publicationUncertain\)\s+\{ noteMeasureFileSaved \(intent\);/);
  assert.equal(entry.split('noteMeasureFileSaved').length,3);
  const note=src('PluginEditorHelpLine.cpp').split('void KirinHyphaEditor::noteMeasureFileSaved')[1].split(/\n\}\n/)[0];
  assert.match(note,/if \(! intent\.automatic\) return;\s+processorRef\.noteCurrentAutoFileWritten \(intent\.presentation, intent\.authority\);\s+observatoryView\.setSavedAutoFilePresentation \(processorRef\.savedAutoFileFor \(intent\.presentation\)\);/);
  assert.doesNotMatch(f,/noteCurrentAutoFileWritten/);
  assert.match(entry,/intent\.modeGeneration != observatoryView\.measureFileModeGeneration\(\)/);
  const memory=src('MeasureProcessorFileExports.h');
  assert.match(memory,/measureModePreference\(\) == 0 && measureFilePresentation\(\) == token/);
  assert.match(memory,/autoWrittenPresentation\.token == token[\s\S]{0,100}autoWrittenPresentation\.takeScope == restoreOrPairTicket\(\)/);
});
test('reopen sees the current processor badge, not an earlier result, and does not change save routing',()=>{
  const life=src('PluginEditorLifecycle.cpp');
  assert.match(life,/setSavedAutoFilePresentation \(processorRef\.savedAutoFileFor \(filePresentation\)\)/);
  const view=src('HyphaObservatoryMeasure.h');
  assert.match(view,/const bool saved = autoResult && presented && savedAutoFilePresentation == measureFileToken/);
  assert.match(view,/const bool savePrimary = autoResult && presented && ! measurement\.active\(\) && ! saved/);
  assert.match(view,/if \(acceptsMeasureFilePresentation \(measureFileToken\) && onMeasureSaveFile\)/);
  assert.match(view,/constexpr auto scope = "Save this SIGNAL result for Kirin OS\. No audio is saved\."/);
  assert.match(view,/Save PRE and POST loudness \(LUFS-M\)/);
});
test('the AUTO face grows its words by 2 px only on a large logical panel, never by shrinking to fit',()=>{
  const face=src('measure/AutoFaceText.h');
  assert.match(face,/c\.logicalWidth >= 900 && c\.logicalHeight >= 600 \? 2 : 0/);
  assert.match(face,/label \(g, c, text, bounds, ink, size \+ float \(faceUp \(c\)\), align\)/);
  const painter=src('measure/AutoInventoryPainter.cpp')+src('measure/AutoInventoryCard.inc');
  assert.doesNotMatch(painter,/roomy \(/);
  assert.match(painter,/const float floor = up > 0 \? 15\.f : 12\.f;/);
});

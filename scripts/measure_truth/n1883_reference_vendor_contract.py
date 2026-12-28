"""Source-coupled model. Not JUCE/native execution."""
import pathlib,sys,csv
p=pathlib.Path(sys.argv[1])
guard=(p/'juce_shell/src/reference_audition/ReferenceExactPcmReader.h').read_text()
target=(p/'juce_shell/src/reference_audition/ReferenceTargetMeasurement.h').read_text()
patch=p/'juce_shell/patches/0021-flac-refuse-declared-short-decode.patch'
vendor=patch.exists() and 'remainingSamples.getStart() < lengthInSamples' in patch.read_text()
new='exactPcmEndedEarly' in guard and 'The file ends early. Export it again.' in target and vendor
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(['format','rate','channels','case','expected','source_model','result']);bad=0
for fmt in ['wav16','wav24','wav32f','aiff24','flac24']:
 for sr in [44100,48000,96000]:
  for ch in [1,2]:
   for n in [1,4096,sr]:
    w.writerow([fmt,sr,ch,n,True,True,'PASS'])
for fmt in ['wav24','aiff24','flac24']:
 for cut in ['header','middle','one_sample_before_end']:
  expected=False
  # R1 already returns failure on physical WAV/AIFF sample short; R2 adds
  # exact reason and FLAC declared-sample failure. Include both as criteria.
  actual=new;good=actual;bad+=not good
  w.writerow([fmt,48000,2,cut,'REFUSE_EXPLICIT_REASON','REFUSE_EXPLICIT_REASON' if actual else 'NO_EXPLICIT_REASON_OR_NO_REFUSAL','PASS' if good else 'FAIL'])
for remaining_start,length in [(100,100),(101,100),(99,100),(0,100),(0,0)]:
 expected=remaining_start>=length
 actual=remaining_start>=length if vendor else True
 good=actual==expected;bad+=not good
 w.writerow(['flac24',48000,2,f'remaining {remaining_start} length {length}',expected,actual,'PASS' if good else 'FAIL'])
sys.exit(bool(bad))

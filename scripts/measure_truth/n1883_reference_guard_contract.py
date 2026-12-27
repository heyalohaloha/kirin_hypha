import pathlib,sys,csv
p=pathlib.Path(sys.argv[1])/'juce_shell/src/reference_audition'
guard=p/'ReferenceExactPcmReader.h'
s=guard.read_text() if guard.exists() else ''
routes={'target':('ReferenceTargetMeasurement.h','exactPcmReader (formats, file)'),'private_or_verified':('ReferenceVerifiedReader.h','exactPcmReader (formats, std::move (stream))'),'reopen':('ReferenceVerifiedReader.h','exactPcmReader (formats, std::make_unique<SharedInput>'),'legacy_receipt':('ReferenceAudioPages.cpp','exactPcmReader (decode->formats, juce::File (receipt.filePath))'),'direct_runtime':('ReferenceAudioPages.cpp','exactPcmReader (decode->formats, juce::File (source.absolutePath))'),'peak_refresh':('ReferencePeakRefresh.h','exactPcmReader (formats, pinned.input())')}
proof=all(x in s for x in ['proof->armed && count != amount','return read && !proof->failed','proof->armed && !ok','WavAudioFormat().getFormatName()','AiffAudioFormat().getFormatName()','format->canHandleFile (file)','~Disarm()'])
bad=0
print('route\tcase\tdecoder_read_success\tmodel_result\texpected\tpass')
for route,(file,token) in routes.items():
 wired=proof and token in (p/file).read_text()
 for case,pcm,short,seek_ok,base in [('WAV complete',True,False,True,True),('AIFF complete',True,False,True,True),('WAV truncation',True,True,True,True),('AIFF truncation',True,True,True,True),('PCM failed seek',True,False,False,True),('compressed packet tail',False,True,True,True),('decoder explicit failure',True,False,True,False)]:
  exp=base and not (pcm and (short or not seek_ok))
  result=base and not(wired and pcm and (short or not seek_ok))
  ok=exp==result;bad+=not ok
  print(route,case,base,result,exp,ok,sep='\t')
sys.exit(bool(bad))

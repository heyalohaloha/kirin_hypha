from pathlib import Path
import sys
p=Path(sys.argv[1])/'juce_audio_processors/processors/juce_AudioProcessor.cpp'
a=p.read_text()
b=a[a.index('const uint32 magicXmlNumber'):a.index('bool AudioProcessor::canApplyBusCountChange')].strip()
for f in ['copyXmlToBinary','getXmlFromBinary']:
 assert ('AudioProcessor::'+f) in b
 b=b.replace('AudioProcessor::'+f,'h751_'+f)
Path(sys.argv[2]).write_text('namespace juce {\n'+b+'\n}\n')

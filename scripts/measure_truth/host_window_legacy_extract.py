"""Extract legacy interleave and silence predicates verbatim from the fixed source."""
import pathlib, subprocess, sys
repo,commit,out=sys.argv[1:];out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
def source(path):return subprocess.check_output(['git','-C',repo,'show',commit+':'+path],text=True)
s=source('juce_shell/src/PluginProcessorMeasurementIngress.cpp')
a=s[s.index('    const int numCh = buffer.getNumChannels();',s.index('bool KirinHyphaProcessorBase::feedMeasurementInput')):s.index('        // The Watch sample starts')]
b=s[s.index('        size_t idx = 0;',s.index('bool KirinHyphaProcessorBase::feedMeasurementInput')):s.index('        // Keep the in-plug-in path')]
(out/'host_window_legacy.h').write_text('#include <cstdint>\n#include <stddef.h>\nnamespace hypha { template<class Buffer> bool copyHostMeasurementWindow(const Buffer& buffer,int windowStartFrame,int windowEndFrame,uint64_t windowNumFrames,float* interleaveScratch,size_t scratchCapacitySamples){\n'+a+b+'return true; } return false; } }\n')
s=source('juce_shell/src/PluginProcessorSignal.cpp')
s=s[s.index('{',s.index('bool KirinHyphaProcessorBase::bufferIsSilent')):]
(out/'host_silence_legacy.h').write_text('#include <cmath>\ntemplate<class Buffer> bool hostSilence(const Buffer& buffer)\n'+s)

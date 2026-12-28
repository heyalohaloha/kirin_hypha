"""Compare actual old/new same-rate gain doubles bitwise by hexadecimal representation."""
import pathlib,subprocess,tempfile,sys
roots=[pathlib.Path(x) for x in sys.argv[1:3]]
results=[]
for i,root in enumerate(roots):
 s=(root/'juce_shell/src/reference_audition/ReferenceTrackingGain.cpp').read_text();a=s.index('double referenceGainHeadroomDb');b=s.index('bool referenceGainExceedsCeiling',a)
 code='#include <algorithm>\n#include <cmath>\n#include <iostream>\n#include <iomanip>\n'
 if i:code+='#include "'+str(root/'juce_shell/src/reference_audition/ReferencePeakCeiling.h')+'"\nusing namespace hypha::reference_audition;\n'
 code+=s[a:b]+'''int main(){for(double b:{-12.,-2.,-1.,-.6,-.3,0.,2.,double(NAN)})for(double a:{-12.,-1.,-.6,-.3,0.,.5,double(NAN)}){std::cout<<std::hexfloat<<referenceGainHeadroomDb(b,aCALL)<<'\\n';}}'''.replace('CALL',',false' if i else '')
 with tempfile.TemporaryDirectory() as t:
  p=pathlib.Path(t);(p/'test.cpp').write_text(code);subprocess.run(['clang++','-std=c++17','-O1','-fsanitize=address,undefined',str(p/'test.cpp'),'-o',str(p/'test')],check=True);results.append(subprocess.check_output([str(p/'test')],text=True).splitlines())
assert len(results[0])==len(results[1])==56
for i,(a,b) in enumerate(zip(*results)):print(f'{i}\t{a}\t{b}\t'+('PASS' if a==b else 'FAIL'))
assert results[0]==results[1]

import test from 'node:test'; import assert from 'node:assert/strict'; import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('zero-channel or zero-sample callback cannot spend fade or prove quiet',()=>{
 const fade=read('juce_shell/src/HyphaPostReturnFade.h'),endpoint=read('juce_shell/src/signal/ProductEndpoint.h');
 assert.match(fade,/if \(audio.getNumChannels\(\) < 1 \|\| audio.getNumSamples\(\) <= 0\) return true;[\s\S]*remaining -= step/);
 assert.match(endpoint,/if \(pcm.getNumChannels\(\) < 1 \|\| pcm.getNumSamples\(\) <= 0\)\s*return std::numeric_limits<float>::quiet_NaN\(\)/);
 assert.match(endpoint,/const auto frames = pcm\.getNumChannels\(\) < 1 \? 0u : static_cast<std::uint32_t> \(std::max \(0, pcm\.getNumSamples\(\)\)\);[\s\S]*if \(frames == 0\) return ownsPostOutput\(\);/);
 assert.match(endpoint,/std::isfinite \(sample\) \? std::max \(peak, sample\) : std::numeric_limits<float>::max\(\)/);
});
test('native test candidate enters actual double buffers at all sizes rather than float projection',()=>{
 const f=read('juce_shell/tests/H799NativeEntryCases.h');
 assert.match(f,/const double exact = std::nextafter \(0\.25, 1\.0\)/);
 assert.match(f,/juce::AudioBuffer<double> a\(channels,frames\), b\(channels,frames\)/);
 assert.match(f,/first->processBlock\(a,midi\)/);assert.match(f,/second->processBlock\(b,midi\)/);
 assert.match(f,/for\(int channels:\{1,2\}\) for\(int frames:\{64,128,512\}\) for\(double rate:\{44100\.,96000\.\}\)/);
 assert.match(f,/64,192000\.,true/);
 assert.match(f,/std::memcmp\(&av,&exact,sizeof\(exact\)\)==0/);
 assert.match(f,/first->releaseResources\(\); first->prepareToPlay\(alternate,frames\)/);
 assert.match(read('juce_shell/tests/StoppedMeasurementScope.h'),/verifyH799NativeEntryMatrix \(passivePost\)/);
});

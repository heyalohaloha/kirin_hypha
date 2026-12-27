import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('waveform cache uses fractional geometry and physical scale without changing measured bins',()=>{
 const c=src('HyphaReferenceComparisonView.cpp'),h=src('HyphaReferenceComparisonView.h');
 assert.match(c,/const double first = double\(x\) \* double\(source.audio.totalSampleFrames\) \/ columns/);
 assert.match(c,/radii\[2\]\[column\]=bp\*gain; radii\[3\]\[column\]=std::sqrt\(be\/\(last-first\)\)\*gain/);
 assert.match(c,/drawing.fillRect \(juce::Rectangle<float> \(float \(x\), float \(center - radius\)/);
 assert.match(c,/pixelWidth = int \(std::ceil \(columns \* dpi\)\)/);
 assert.match(h,/float cacheDpi = 0.f/);
 assert.match(c,/cacheDpi != dpi[\s\S]*cacheColumns != columns \|\| cacheHeight != height/);
 assert.doesNotMatch(c,/g.drawImageAt \(waveformCache/);
});
test('SIGNAL singleton stays a dot, missing or nonmonotone X starts new path',()=>{
 const c=src('measure/SignalComparisonPainter.h');
 assert.match(c,/if \(last && ! connected\)[\s\S]*isolated.addEllipse/);
 assert.match(c,/if \(! inRange \(p\) \|\| ! validValue \(v\)\)[\s\S]*?finishRun\(\);\s*continue;/);
 assert.match(c,/if \(last && here.x > last->x\) connected = true;\s*else finishRun\(\);\s*path.add \(here\);/);
 assert.match(c,/path.gap\(\);\s*last.reset\(\);/);
 assert.match(c,/g.fillPath \(isolated\)/);assert.match(c,/PathStrokeType::curved, juce::PathStrokeType::rounded/);
});
test('TIME glow rounding changes no observation path or thickness',()=>{
 const c=src('HyphaTimeSnapshotTraces.h');
 // 観測の点を単調な曲線で通し、太さは呼ぶ側の値のまま、丸い継ぎ目で引く。1 点だけの区間は点のまま残す。
 assert.match(c,/monotone_curve::appendThrough \(one, run\)/);
 assert.match(c,/g.strokePath \(line, juce::PathStrokeType \(width, juce::PathStrokeType::curved,\s*juce::PathStrokeType::rounded\)\)/);
 assert.match(c,/run.size\(\) == 1u[\s\S]*?lone.addEllipse[\s\S]*?g.fillPath \(lone\)/);
});

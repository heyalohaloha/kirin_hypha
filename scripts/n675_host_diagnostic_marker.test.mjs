import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
const src = fs.readFileSync(new URL('../juce_shell/src/signal/ProductAdmissionDiag.cpp', import.meta.url),'utf8');
test('late opt-in works for a running DAW and does not persist permission to append',()=>{
 const location=src.slice(src.indexOf('const juce::File& admissionLog'),src.indexOf('bool mayAppendAdmissionRow'));
 const guard=src.slice(src.indexOf('bool mayAppendAdmissionRow'),src.indexOf('bool appendAdmissionDiagnostic'));
 assert.match(location,/return dir.getChildFile \("auto-admission.tsv"\)/);
 assert.doesNotMatch(location,/existsAsFile|appendText|createDirectory/);
 assert.match(guard,/file\.getSiblingFile \("enable-auto-admission"\)\.existsAsFile\(\)/);
 assert.match(guard,/if \(! mayAppendAdmissionRow \(log\)\) return false;[\s\S]*if \(! policy\.enter \(0\)\) return false;[\s\S]*if \(! mayAppendAdmissionRow \(log\)\) return false;/);
 assert.match(guard,/row\.getNumBytesAsUTF8\(\) \+ 1u;[\s\S]*! appendFitsDiagnosticSegment \(0, bytes\)\) return false;[\s\S]*! appendFitsDiagnosticSegment \(static_cast<std::size_t> \(log\.getSize\(\)\), bytes\)[\s\S]*"auto-admission.previous.tsv"[\s\S]*if \(! log\.moveFileTo \(old\)\) return false;[\s\S]*return log\.appendText/);
 const policy=fs.readFileSync(new URL('../juce_shell/src/signal/AdmissionDiagnosticTransition.h',import.meta.url),'utf8');
 assert.match(policy,/admissionSegmentLimit = 128u \* 1024u;[\s\S]*oldBytes <= admissionSegmentLimit && bytes <= admissionSegmentLimit - oldBytes/);
});

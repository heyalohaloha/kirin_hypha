import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

test('existing diagnostic opt-in covers request, press, obstruction and AU host reports', () => {
  const code = readFileSync(new URL('../juce_shell/src/signal/ProductAdmissionDiag.cpp', import.meta.url), 'utf8');
  assert.match(code, /return file != juce::File \{\} && file\.getSiblingFile \("enable-auto-admission"\)\.existsAsFile\(\);/);
  assert.match(code, /bool appendBounded[\s\S]*?if \(! mayAppendAdmissionRow \(log\)\) return false;[\s\S]*?appendFitsDiagnosticSegment[\s\S]*?return log\.appendText/);
  assert.equal(code.match(/\.appendText \(/g)?.length, 1);
  const get = (name, until) => code.slice(code.indexOf(name), code.indexOf(until, code.indexOf(name) + name.length));
  assert.match(get('void appendLogicStartRequest (', 'Word beginLogicAutoPress ('), /if \(! mayAppendAdmissionRow \(log\)\) return;[\s\S]*appendBounded \(log, row\);/);
  assert.match(get('Word beginLogicAutoPress (', 'bool appendLogicAutoPress ('), /if \(! mayAppendAdmissionRow \(log\)\) return 0;[\s\S]*return appendLogicAutoPress .* \? press : 0;/);
  assert.match(get('bool appendLogicAutoPress (', 'Observation::Observation'), /if \(! mayAppendAdmissionRow \(log\)\) return false;[\s\S]*return appendBounded \(log, row\);/);
  assert.match(get('bool appendAdmissionDiagnostic (', 'void appendLogicStartRequest ('), /return appendBounded \(log, row\);/);
  const au = get('void Observation::auHost (', 'void Observation::pre (');
  assert.match(au, /if \(appendBounded \(\*log, row\)\) seen = report;/);
  assert.equal(au.match(/seen = report;/g)?.length, 1);
});

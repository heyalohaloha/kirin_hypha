import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import test from 'node:test';

const root = new URL('../', import.meta.url);
const read = (path) => readFileSync(new URL(path, root), 'utf8');
const src = 'juce_shell/src';
const sources = readdirSync(new URL(src, root), { recursive: true })
  .filter((name) => /\.(h|cpp)$/.test(name)).map((name) => [name, read(`${src}/${name}`)]);
const causeHeader = read(`${src}/signal/ProductWaitCause.h`);
const causes = causeHeader.match(/enum class Cause[^{]*\{([^}]*)\}/)[1]
  .replace(/\/\/[^\n]*/g, '').split(',').map((s) => s.trim()).filter(Boolean);

test('every withdrawal names its reason', () => {
  for (const [name, text] of sources) {
    assert.doesNotMatch(text, /invalidateForNativeRelease\s*\(\s*\)/, name);
    assert.doesNotMatch(text, /(?:\brevoke|->revoke) \(\);\s*$(?<!module->api->revoke \(\);)/m, name);
  }
  assert.match(read(`${src}/signal/ProductPair.h`), /void revoke \(WaitCause why, Word ms = 0\)/);
  assert.match(read(`${src}/signal/ProductEndpoint.h`), /invalidateForNativeRelease \(wait_cause::Cause cause\)/);
});

test('the Rust codes are the same numbers as the C++ table', () => {
  const rust = read('crates/kirin_hypha_ffi/src/measure_signal_end_cause.rs');
  const codes = [...rust.matchAll(/const ([A-Z_]+): u8 = (\d+);/g)];
  assert.equal(codes.length, 12);
  for (const [, name, value] of codes) {
    const camel = name.toLowerCase().replace(/_(.)/g, (_, c) => c.toUpperCase());
    assert.equal(causes.indexOf(camel), Number(value), name);
  }
});

test('every cause has a word, and the audio thread only touches atomics', () => {
  for (const cause of causes) assert.match(causeHeader, new RegExp(`case Cause::${cause}: return "`), cause);
  const book = causeHeader.slice(causeHeader.indexOf('class Book'), causeHeader.indexOf('inline Book endBook'));
  assert.doesNotMatch(book, /mutex|lock_guard|new |String|vector/);
});

test('the table is compared by name, never by number', () => {
  for (const [name, text] of sources) assert.doesNotMatch(text, /endCause\s*[!=]=\s*[1-9]/, name);
  assert.match(read(`${src}/signal/ProductSignalTypes.h`), /endCause != static_cast<std::uint8_t> \(signal_product::wait_cause::Cause::userStop\)/);
});

test('a new press takes the last reason off the screen', () => {
  assert.match(read(`${src}/signal/ProductAutoEnd.h`),
    /action && action != autoEndAction\)[\s\S]{0,200}if \(r\.ended\) \{ r\.forgetEnd\(\);/);
});

test('the saved item is the one after the last passed, not the length of the list', () => {
  assert.match(read(`${src}/signal/ProductAutoEnd.h`), /r\.lastOrdinal \+ 1\)/);
});

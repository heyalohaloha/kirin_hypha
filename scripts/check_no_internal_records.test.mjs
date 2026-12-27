import { test } from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

// Pushing publishes every tracked file. Names of people, this machine's paths and work records stay out.
// The words are built from pieces so that this file does not contain them.
const words = [
  '/Us' + 'ers/' + 'ni' + 'shio', 'ni' + 'shio' + 'dai' + 'suke', 'Sky' + 'dive', '窓 ' + '[0-9]',
  'HAND' + 'OFF[_-][0-9]', 'NEXT_' + 'SESSION', '\\bout' + 'box\\b',
];
// Files already public in v1.1.59 are left as they are.
const published = new Set([
  'scripts/check_no_internal_records.test.mjs', // only for the public file names listed below
  'docs/hypha_pre_post_blind_feasibility_20260906.md',
  'docs/hypha_responsive_typography_plan_20260910.md',
  'docs/hypha_space_attack_plan_20260906.md',
  'docs/reference_os_preparation_handoff_20260910.md',
  'docs/reference_publication_refresh_handoff_20260910.md',
  'docs/reference_runtime_v2_handoff_20260905.md',
  'docs/security/public_hygiene_change_manifest_20261005.md',
  'docs/security/public_repo_exposure_audit_20261005.md',
  'docs/security/public_repo_h1_decision_matrix_20261005.md',
]);
const root = fileURLToPath(new URL('..', import.meta.url));

// The comments of a source text. What stands in a string is no comment, whatever it looks like.
function commentsOf(file, text) {
  if (/\.(toml|py|sh|zsh|ps1|cmake|txt|yml|yaml|lua)$/.test(file))
    return (text.match(/"(?:\\.|[^"\\\n])*"|'[^'\n]*'|#[^\n]*/g) ?? []).filter(part => part.startsWith('#'));
  const cpp = /R"([^(\s"]*)\([\s\S]*?\)\1"|"(?:\\[\s\S]|[^"\\])*"|'(?:\\.|[^'\\\n])'|\/\/[^\n]*|\/\*/g;
  // A Rust raw string ends at its quote and the same number of #, none included: a backslash escapes nothing there.
  const rust = /(?<![A-Za-z0-9_])[bc]?r(#*)"[\s\S]*?"\1|"(?:\\[\s\S]|[^"\\])*"|'(?:\\.|[^'\\\n])'|\/\/[^\n]*|\/\*/g;
  // A slash where a value may start opens a regular expression; a quote inside it opens no string.
  const script = /`(?:\\[\s\S]|[^`\\])*`|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|\/\/[^\n]*|\/\*|(?<=(?:^|[-=(,:[!&|?{};+*%<>~^]|\breturn)\s*)\/(?:\\.|\[(?:\\.|[^\]\\\n])*\]|[^/\\\n[])+\//g;
  const nests = /\.rs$/.test(file);
  const token = /\.m?js$/.test(file) ? script : nests ? rust : cpp;
  const comments = [];
  for (let match = token.exec(text); match; match = token.exec(text)) {
    if (match[0].startsWith('//')) comments.push(match[0]);
    if (match[0] !== '/*') continue;
    // A block comment of Rust holds others; elsewhere the first */ ends it.
    const marks = nests ? /\/\*|\*\//g : /\*\//g;
    marks.lastIndex = token.lastIndex;
    let depth = 1;
    for (let mark; depth > 0 && (mark = marks.exec(text));) depth += mark[0] === '/*' ? 1 : -1;
    const end = depth === 0 ? marks.lastIndex : text.length;
    comments.push(text.slice(match.index, end));
    token.lastIndex = end;
  }
  return comments;
}

test('no tracked file brings an internal name, a local path or a work record', () => {
  let found = '';
  try {
    found = execFileSync('git', ['grep', '-I', '-i', '-l', '-E', words.join('|')], { cwd: root, encoding: 'utf8' });
  } catch (error) {
    if (error.status !== 1) throw error; // 1: nothing matched
  }
  assert.deepEqual(found.split('\n').filter(Boolean).filter(file => ! published.has(file)), []);
});

test('no comment in the source says who in the team asked for or decided something', () => {
  const who = ['本' + '人', '監' + '督', '窓' + '[0-9]'].join('|');
  let found = '';
  try {
    found = execFileSync('git', ['grep', '-I', '-l', '-E', who, '--', 'crates', 'juce_shell/src', 'juce_shell/tests', 'juce_shell/tools'],
                         { cwd: root, encoding: 'utf8' });
  } catch (error) {
    if (error.status !== 1) throw error;
  }
  const named = new RegExp(who), one = who.split('|')[0];
  const inComments = (file, text) => commentsOf(file, text).filter(comment => named.test(comment));
  // Only comments: a sentence on the screen or in test data may well need the same words.
  for (const comment of [`int a; // ${one}`, `/* first\n   ${one} */`, `const char* s = "x"; // ${one}`])
    assert.equal(inComments('a.h', comment).length, 1, comment);
  for (const text of [`{ "x", u8"${one}" },`, `#define LABEL u8"${one}"`, `auto t = u8"https://example.com/${one}";`, `auto t = "/* \\" ${one} */";`])
    assert.equal(inComments('a.h', text).length, 0, text);
  for (const [file, text] of [['a.rs', `/* outer /* inner */ ${one} */`], ['a.rs', `let p = r"C:\\"; // ${one} "`],
                              ['a.rs', `let p = br"\\"; /* ${one} */`], ['a.mjs', `const q = /["']/g; // ${one} "`],
                              ['a.mjs', String.raw`return /\/"/.test(x); // ` + `${one} "`], ['a.h', `/* a /* b */ int x; // ${one}`]])
    assert.equal(inComments(file, text).length, 1, text);
  for (const [file, text] of [['a.rs', `let s = r"// ${one}";`], ['a.rs', `let s = r#"a " /* ${one} */"#;`],
                              ['a.mjs', `const n = a / b; const s = "// ${one}";`], ['a.h', `/* a /* b */ auto s = "${one}";`]])
    assert.equal(inComments(file, text).length, 0, text);
  assert.equal(inComments('a.toml', `a = 1 # ${one}`).length, 1);
  assert.equal(inComments('a.toml', `a = "# ${one}"`).length, 0);
  assert.deepEqual(found.split('\n').filter(Boolean)
    .filter(file => inComments(file, readFileSync(new URL(file, new URL('..', import.meta.url)), 'utf8')).length), []);
});

import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
import { resolve } from 'node:path';

const rules = [
  ['work ticket', /\b(?:N\d{3,6}|[BWHF]-\d{3,7})\b/],
  ['development version', /\b(?:v33z\d+[a-z]+|v33z\d+|v392[-\w]*)\b/i],
  ['qualification or review label', /\b(?:U07Q|QAINT|49-checkpoint)\b/i],
  ['internal reviewer name', new RegExp(`\\b(?:${['Sky' + 'dive', 'As' + 'tra', 'Te' + 'rra'].join('|')})\\b`, 'i')],
  ['development shelf or local path', /(?:\bHN_NEXT\b|JOBS_\d+|DOT-SYSTEM-|\/Users\/[^/]+\/|Internal review only)/i],
  ['code revision in public copy', /(?:\x60[0-9a-f]{8,40}\x60|\bcommit\s+[0-9a-f]{8,40}\b)/i],
  ['publication/test tooling', /(?:\b(?:Clippy|CTest|Cargo|native-test Rust archive)\b|\b(?:claude|codex|audit)\/[a-z0-9][\w/-]{4,})/i],
];
export function findInternalLabels(text) {
  return text.split('\n').flatMap((line, n) =>
    rules.filter(([, term]) => term.test(line)).map(([kind]) => ({ line: n + 1, kind })));
}
if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const args = process.argv.slice(2);
  if (!args.length) {
    console.error('Pass one or more draft files, or - to inspect subject lines on stdin.');
    process.exitCode = 2;
  }
  for (const file of args) {
    const found = findInternalLabels(readFileSync(file === '-' ? 0 : file, 'utf8'));
    console.log(file + ': ' + found.length + ' label findings');
    for (const {line, kind} of found) console.log(file + ':' + line + ': ' + kind);
    if (found.length) process.exitCode = 1;
  }
}

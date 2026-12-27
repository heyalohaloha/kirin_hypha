#!/usr/bin/env node
// Public release only. A host row that starts the stopped measurement without a judged real-device
// record stays in the pending file, and the public table must say Checking for it: a version never
// promises a start that nobody has judged on a real device.
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

export function pendingRows(tsv) {
  const lines = tsv.split(/\r?\n/).filter((line) => line.trim() !== '');
  if (lines.length === 0) throw new Error('the pending file has no header');
  return lines.slice(1).map((line, index) => {
    const cells = line.split('\t');
    if (cells.length !== 3 || cells.some((cell) => cell.trim() === '')) throw new Error(`row ${index + 2}: three filled cells are needed`);
    return { row: cells[0], state: cells[1], reason: cells[2] };
  }).filter((entry) => entry.state !== '済');
}

// The rows a public table does not mark as Checking. The last cell says whether the start is offered.
export function promisedRows(rows, table) {
  const lines = table.split(/\r?\n/).filter((line) => line.startsWith('| ')).map((line) => line.split('|').slice(1, -1).map((cell) => cell.trim()));
  return rows.filter(({ row }) => {
    const [host, format, system] = row.split(' / ');
    const os = { macOS: 'Mac', Windows: 'Windows' }[system];
    const found = lines.filter((cells) => cells[0] === host && cells[1].startsWith(os ?? '?') && cells[1].endsWith(`, ${format}`));
    return found.length !== 1 || found[0].at(-1) !== 'Checking / 確認中';
  });
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const read = (name) => readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', name), 'utf8');
  const left = pendingRows(read('docs/release/1.1.60-stopped-rows-pending.tsv'));
  const wrong = ['README.md', 'docs/release/1.1.60-daw-feature-evidence.md'].flatMap((name) => promisedRows(left, read(name)).map((entry) => ({ name, ...entry })));
  for (const entry of wrong) console.error(`${entry.name} must say Checking: ${entry.row} — ${entry.reason}`);
  console.log(wrong.length ? `stopped rows: ${wrong.length} promised without a judgement` : `stopped rows: ${left.length} left, each published as Checking`);
  process.exitCode = wrong.length ? 1 : 0;
}

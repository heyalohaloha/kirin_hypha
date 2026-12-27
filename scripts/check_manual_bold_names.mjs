#!/usr/bin/env node

// 説明書（docs/manual）の太字の日本語は、画面に出る日本語そのものか、段の見出しなどの理由つきの例外だけ。
// 画面の字を替えた時に、説明書に古い釦の名が残るのを止める。英語の太字は見出しと例が多いので見ない。

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const plain = text => text.replace(/[\s　。.:：]/g, '');
const japanese = /[ぁ-んァ-ヶ一-龥]/;
const escaped = text => text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

export function screenNames(sources) {
  const names = sources.flatMap(text => [...text.matchAll(/\{\s*(?:u8)?"(?:[^"\\]|\\.)*"\s*,\s*u8"((?:[^"\\]|\\.)*)"/g)].map(m => m[1].replace(/\\n/g, ' ')));
  return {
    joined: names.map(plain).join('\n'),
    shapes: names.filter(name => /%\d|\{\w+\}/.test(name))
      .map(name => new RegExp('^' + escaped(plain(name)).replace(/%\d|\\\{\w+\\\}/g, '.+?') + '$')),
  };
}

export function boldNames(markdown) {
  return markdown.split('\n').flatMap((line, index) => [...line.matchAll(/\*\*(.+?)\*\*/g)]
    .flatMap(match => match[1].split(/\s*(?:→|／|・|>)\s*/))
    .map(name => name.replace(/^[\s「。、]+|[\s」。、:：]+$/g, ''))
    .filter(name => name.length > 1 && japanese.test(name))
    .map(name => ({ line: index + 1, name })));
}

export function findUnknown(documents, names, kept) {
  return documents.flatMap(({ file, text }) => boldNames(text)
    .filter(({ name }) => !names.joined.includes(plain(name)) && !names.shapes.some(shape => shape.test(plain(name)))
      && !kept.has(file + '\t' + name) && !kept.has('*\t' + name))
    .map(({ line, name }) => `${file}:${line}: ${name}`));
}

export function audit(root = ROOT) {
  const list = (dir, test) => fs.readdirSync(path.join(root, dir)).filter(test).sort();
  const read = (dir, file) => fs.readFileSync(path.join(root, dir, file), 'utf8');
  const names = screenNames(list('juce_shell/src', file => /^HyphaJapanese\w*\.(?:cpp|h)$/.test(file)).map(file => read('juce_shell/src', file)));
  const documents = list('docs/manual', file => file.endsWith('.md')).map(file => ({ file, text: read('docs/manual', file) }));
  const rows = read('scripts', 'manual_bold_kept.tsv').split('\n').filter(row => row && !row.startsWith('#')).map(row => row.split('\t'));
  const errors = rows.filter(row => row.length !== 3 || !row[2]).map(row => `理由の無い例外：${row.join(' | ')}`);
  const used = new Set(documents.flatMap(({ file, text }) => boldNames(text).flatMap(({ name }) => [file + '\t' + name, '*\t' + name])));
  errors.push(...rows.filter(row => !used.has(row[0] + '\t' + row[1])).map(row => `説明書にもう無い例外：${row[0]} ${row[1]}`));
  return errors.concat(findUnknown(documents, names, new Set(rows.map(row => row[0] + '\t' + row[1]))).map(row => `画面に無い太字：${row}`));
}

if (process.argv[1] && fs.realpathSync(process.argv[1]) === fs.realpathSync(fileURLToPath(import.meta.url))) {
  const errors = audit();
  for (const error of errors) console.error(error);
  console.log('manual bold names: ' + (errors.length ? `${errors.length} mismatch(es)` : 'PASS'));
  process.exitCode = errors.length ? 1 : 0;
}

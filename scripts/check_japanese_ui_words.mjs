#!/usr/bin/env node

// Hypha の日本語の画面の字は、仕事の道具の言い方にそろえる（2026-12-25、Kirin OS と同じ言葉）。
// 決まりは docs/japanese_ui_words.md。口語の形が画面の字へ戻るとここで落ちる。
// 例外は scripts/japanese_ui_words_kept.tsv に理由を付けて置く。

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { literals } from './check_screen_text.mjs';

const japanese = /[ぁ-んァ-ヶ一-龠々]/;
// 画面に出ない物：折り返しの語の表、配らない認定用の組み立て。
const offScreen = [/HyphaTextStyle\.cpp$/, /^juce_shell\/src\/u07q\//,
  // 開発者が APP の取り込みを確かめる道具（配布しない）。
  /^juce_shell\/tools\/app_compare_mac\/HelperMain\.mm$/];

// どの字（釦・見出し・MENU・札・文）にも出さない形。
export const everywhere = [
  [/足[すしせさ](?!り)/, '追加'], [/(?<!除)外[すしせさ]/, '解除・除外'], [/選[ばびぶべん]/, '選択'],
  [/作[らりるれろっ](?!業)/, '作成'], [/確かめ/, '確認'], [/比べ/, '比較'],
  [/測[らりるれろっ]|測り/, '測定'], [/読み直/, '再読み込み'], [/使[わいうえおっ]/, '使用'],
  [/始め/, '開始'], [/止め/, '停止'], [/やめ[るてたまよ]/, '中止'],
  [/消[すしせさそ]/, '削除・解除'], [/捨て/, '破棄'], [/写[すし]/, 'コピー'],
  [/鳴ら/, '再生'], [/つな[がぎぐげご](?!り)/, '接続'], [/隠[すしせさ]/, '非表示'],
  [/探[すしせさ]/, '検索'], [/変え/, '変更'], [/測れる限界/, '測定限界'],
  [/(?<![地合構])図/, 'グラフ'], [/数字/, '数値'], [/大きさ/, '音量・LUFS・サイズ'],
  [/計測/, '測定'],
  [/釦/, 'ボタン'],
  [/くわし|詳しく/, '詳細'], [/ずっと/, 'リセットまで'], [/いちばん/, '最大'],
  [/音が来てい/, '入力信号がありません'], [/ください|下さい/, 'です・ますの 1 文'],
];
// 文の中では使ってよいが、釦・見出し・MENU・札には出さない形。
export const labelOnly = [
  [/もう一度/, '再〜・再試行'], [/まだ/, '未〜・〜はありません'], [/ほかの/, 'その他の・別の'],
  [/聴く/, '試聴'],
];
// 「。」も丁寧な文末も無い字を、釦・見出し・MENU・札とする。
export const isLabel = text => !text.includes('。') && !/(ます|ません|です|でした)(（[^）]*）|）|」)?(\n|$)/.test(text);

export function findings(text, kept = []) {
  // 例外の字は、その部分だけを外して残りを見る。取り消し（キャンセル）は「消す」ではない。
  let rest = text.replaceAll('取り消', '');
  for (const piece of kept) rest = rest.replaceAll(piece, '');
  const rules = isLabel(text) ? [...everywhere, ...labelOnly] : everywhere;
  return rules.flatMap(([pattern, use]) => {
    const match = rest.match(pattern);
    return match ? [{ word: match[0], use }] : [];
  });
}

export function readKeptWords(root) {
  const file = path.join(root, 'scripts', 'japanese_ui_words_kept.tsv');
  return fs.readFileSync(file, 'utf8').split('\n')
    .filter(line => line.trim() && !line.startsWith('#'))
    .map(line => {
      const [piece, reason] = line.split('\t');
      if (!reason?.trim()) throw new Error(`japanese_ui_words_kept.tsv: 理由が無い「${piece}」`);
      return piece.replaceAll('\\n', '\n');
    });
}

function screenSources(root) {
  const found = [];
  const visit = relative => {
    for (const entry of fs.readdirSync(path.join(root, relative), { withFileTypes: true })) {
      const child = `${relative}/${entry.name}`;
      if (entry.isDirectory()) visit(child);
      else if (/\.(cpp|h|inc|mm)$/.test(entry.name) && !offScreen.some(rule => rule.test(child)))
        found.push(child);
    }
  };
  visit('juce_shell/src');
  visit('juce_shell/tools');
  return found;
}

// 英語の組に有る DAW の名は、日本語の文にも書く。
const dawNames = ['Logic', 'Cubase', 'Nuendo', 'Pro Tools', 'Studio One', 'Studio Pro', 'REAPER', 'Ableton', 'Bitwig', 'Cakewalk', 'Sonar', 'FL Studio'];
export const missingDawNames = (english, text) =>
  dawNames.filter(name => new RegExp(`\\b${name}\\b`).test(english) && !text.includes(name));

// pairs: [{ english, text, where }]。DAW 名の抜けと、句点の有無だけが違う文を返す（英語の「.」に合わせた写しは除く）。
export function pairFindings(pairs, kept = []) {
  const errors = [];
  const seen = new Map();
  for (const { english, text, where } of pairs) {
    // 例外の表に有る字を含む文は、DAW 名を問わない（理由は表に書く）。
    for (const name of kept.some(piece => text.includes(piece)) ? [] : missingDawNames(english, text))
      errors.push(`${where}: 英語に有る「${name}」が日本語に無い: ${text.replaceAll('\n', '\\n')}`);
    const bare = text.replaceAll('。', '');
    const first = seen.get(bare);
    // 英語の組も「.」の有無だけが違う時は写し（部品と 1 文）。日本語の「。」もそれに従うのでよい。
    if (first && first.text !== text && first.english.replace(/\.$/, '') !== english.replace(/\.$/, ''))
      errors.push(`${where}: 句点の有無だけが違う文がある（${first.where}）: ${text.replaceAll('\n', '\\n')}`);
    if (!first) seen.set(bare, { english, text, where });
  }
  return errors;
}

export function audit(root) {
  const kept = readKeptWords(root);
  const errors = [];
  const used = new Set();
  const pairs = [];
  for (const file of screenSources(root)) {
    const catalog = /\/HyphaJapanese[^/]*$/.test(file);
    let previous = '';
    for (const { text, line } of literals(fs.readFileSync(path.join(root, file), 'utf8'))) {
      // 表の 1 組は「英語, 日本語」の順。英語の字だけを直前に覚える。
      if (!japanese.test(text)) { previous = text; continue; }
      if (catalog && previous) pairs.push({ english: previous, text, where: `${file}:${line}` });
      previous = '';
      for (const piece of kept) if (text.includes(piece)) used.add(piece);
      for (const { word, use } of findings(text, kept))
        errors.push(`${file}:${line}: 「${word}」は「${use}」にする: ${text.replaceAll('\n', '\\n')}`);
    }
  }
  errors.push(...pairFindings(pairs, kept));
  for (const piece of kept)
    if (!used.has(piece)) errors.push(`japanese_ui_words_kept.tsv: 使っていない例外「${piece}」`);
  return errors;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const errors = audit(path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..'));
  if (errors.length) {
    console.error(errors.join('\n'));
    console.error(`japanese UI words: FAIL (${errors.length})`);
    process.exit(1);
  }
  console.log('japanese UI words: PASS');
}

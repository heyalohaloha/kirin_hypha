// A documentation/source contract; no DSP, filesystem export, DAW, or device is run.
import test from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, extname, join, resolve } from 'node:path';

const manuals = ['live_compare','blind','ab_compare','record'].map(n=>`docs/manual/${n}.md`);
const read = path => readFileSync(path, 'utf8');
const src = path => read('juce_shell/src/'+path);
const live = read(manuals[0]), blind=read(manuals[1]), ab=read(manuals[2]), record=read(manuals[3]);
const slug = text => text.trim().toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu,'').replace(/\s/g,'-');
const requirement = (s,parts) => {
  let last=-1;
  for (const text of parts){
    const at=s.indexOf(text,last+1);
    assert.ok(at>last,text);
    last=at;
  }
};

test('fixed PRE/POST version, product version source and legacy Record formatting stay distinct',()=>{
  for(const module of ['hypha_pre','hypha_post']){
    assert.match(read(`crates/${module}/Cargo.toml`),/^version = "1\.1\.60"$/m);
  }
  assert.match(read('juce_shell/CMakeLists.txt'),/file\(READ "[^"]+crates\/hypha_pre\/Cargo\.toml" KIRIN_CARGO_TOML\)/);
  assert.match(record, /Hypha 1\.1\.60/);
  assert.match(record, /Kirin OS 1\.8\.0/);
  assert.match(record, /saved `\.kirin`/);
  assert.match(record, /Do not rename it to `\.hyphameasure`/);
});

test('LINKS: these local targets and Markdown anchors exist, including the README index',()=>{
  for(const file of manuals){
    const body=read(file);
    assert.ok(body.includes('../../README.md#the-full-manual'), file);
    for(const [,url] of body.matchAll(/!?\[[^\]\n]+\]\(([^)\s]+)\)/g)){
      if(/^[a-z]+:/i.test(url))continue;
      const [path,anchor]=url.split('#');
      const target=path?resolve(dirname(file),path):file;
      assert.ok(existsSync(target),`${file}: ${url}`);
      if(anchor && extname(target)==='.md'){
        const data=read(target);
        const headings=[...data.matchAll(/^#+ (.+)$/gm)].map(([,name])=>slug(name));
        assert.ok(headings.includes(decodeURIComponent(anchor)) || data.includes(`id="${anchor}"`),`${file}: ${url}`);
      }
    }
  }
  const index=read('README.md');
  for(const page of manuals) assert.ok(index.includes(`(${page})`),page);
});

test('LISTEN: the same normal names and separate selection, audible and no newly saved result',()=>{
  const footer=src('HyphaObservatoryViewFooter.cpp');
  const menu=src('PluginEditorLiveBlind.cpp');
  assert.match(footer,/liveCompareButton.setButtonText \("LISTEN"\)/);
  assert.match(menu,/addItem \(menu, 40, "LISTEN"/);
  assert.match(menu,/addSubMenu \("MATCH SPAN"/);
  assert.match(menu,/addItem \(41, "MATCH"/);
  const quick=live.split('## LISTEN in one pass')[1].split('## Compare with audio')[0];
  requirement(quick,['Seeing the control or restoring a project does not start LISTEN','Check which source is audible','creates no result file']);
  requirement(quick,['フッターに無い場合は','実際にどちらの音が鳴っているか','比較結果ファイルも作られません']);
});

test('BLIND: hear both → reveal → optional preview/SAVE PNG; receipt is not the preview',()=>{
  const screen=src('HyphaBlindScreen.h'), ja=src('HyphaJapaneseBlind.cpp');
  for(const key of ['SOURCE 1','SOURCE 2','REVEAL','END','SAVE IMAGE']) assert.ok(screen.includes(`"${key}"`),key);
  assert.ok(ja.includes('{ "Which do you prefer?", u8"どちらが好みですか？" }'));
  assert.ok(ja.includes('{ "SAVE IMAGE", u8"画像を保存" }'));
  assert.match(src('HyphaBlindImageSheet.h'),/save \{ "SAVE"/);
  assert.match(src('HyphaBlindResultImage.h'),/pixelSize = 1080/);
  assert.match(src('HyphaLiveBlindComponent.cpp'),/"\*\.png", true/);
  requirement(blind,['SOURCE 1／SOURCE 2','割り当てを表示する操作で、保存ではありません','**SAVE** で保存先を確定']);
  requirement(blind,['**SAVE IMAGE** opens the image preview','does not write a file','1080 × 1080 PNG','is not an export']);
});

test('A/B: actual START A/B distinct from PRE2, and BLIND image is a different export',()=>{
  const menu=src('CandidateCompareMenu.h');
  assert.match(src('HyphaCandidatePlacementCard.h'),/PRE1 → A → PRE2 → B → POST/);
  assert.match(menu,/#include "HyphaCandidatePlacementCard.h"/);
  assert.match(menu,/addColouredItem \(1, "START A\/B"/);
  requirement(ab,['select PRE2','explicitly choose **START A/B**','does not start A/B','A/B itself does not create a result file','is a separate export']);
  assert.match(ab,/図を見ただけでは始まりません/);
  assert.match(ab,/REFERENCEの \*\*A／B\*\* はこの配置で始める \*\*START A\/B\*\* とは別/);
});

test('Record: DAW start, old original and unrelated UI do not prove a new save',()=>{
  const footer=src('HyphaObservatoryViewFooter.cpp');
  assert.match(footer,/stopButton.setVisible \(role == Role::post && recordActive/);
  requirement(record,['use the DAW\'s Record control','not evidence that a recording was saved','saved `\.kirin`','not by itself proof that recording finished']);
  requirement(record,['新規録音はDAWの録音操作','ファイルが保存されたことにはなりません','測定結果の拡張子に変更して開き直さない']);
});

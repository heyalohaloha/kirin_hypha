import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const r=process.env.W2_ROOT||process.cwd(), read=f=>fs.readFileSync(path.join(r,'juce_shell',f),'utf8');
test('both platform choosers show the conditional limitation before selecting',()=>{
 const mac=read('tools/app_compare_mac/ProductPickerSheet.h'),win=read('src/app_compare/PostAppWinPickerMenu.h');
 assert.match(mac,/sourceHint = .*NSLocalizedString\(@"Protected or external audio may be unavailable\.", nil\)[\s\S]*?\[view addSubview:sourceHint\]/);
 assert.match(win,/menu.addSectionHeader \(hypha::i18n::tr \("Protected or external audio may be unavailable\."\)\);[\s\S]*?for \(const auto& source : rows\)/);
 assert.match(read('tools/app_compare_mac/ja.lproj/Localizable.strings'),/保護された音声や外部機器への再生は比較できない場合があります/);
 assert.match(read('src/HyphaJapaneseAppReasonEntries.h'),/保護された音声や外部機器への再生は比較できない場合があります/);
});

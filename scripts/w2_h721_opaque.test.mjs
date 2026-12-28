import test from 'node:test'; import assert from 'node:assert/strict'; import fs from 'node:fs'; import path from 'node:path';
const r=process.env.W2_ROOT||process.cwd(), read=f=>fs.readFileSync(path.join(r,'juce_shell/src',f),'utf8');
test('comparison only uses an opaque instance',()=>{
  const s=read('HyphaReferenceAppEntryMenu.h'), l=read('HyphaKirinPopupMenu.h');
  assert.match(s,/items\.setLookAndFeel \(&kirin_popup::opaqueAppearance\(\)\)/);
  assert.match(l,/if \(opaqueBackground\)\s*setColour \(juce::PopupMenu::backgroundColourId, select_menu::window.withAlpha \(1\.0f\)\)/);
  assert.match(l,/static LookAndFeel lookAndFeel \(true\)/);
  assert.match(l,/appearance\(\)[\s\S]*?static LookAndFeel lookAndFeel;/);
});

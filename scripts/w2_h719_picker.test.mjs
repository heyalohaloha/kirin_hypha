import assert from 'node:assert/strict';import test from 'node:test';import fs from 'node:fs';import path from 'node:path';
const root=(process.env.W2_ROOT || process.cwd());const p=path.join(root,'juce_shell/tools/app_compare_mac');
const s=fs.readFileSync(path.join(p,'ProductPickerSheet.h'),'utf8');
test('one authoritative hover/focus frame; no stale per-row pointer flag',()=>{
 assert.doesNotMatch(s,/pointerInside/);
 assert.match(s,/\[target outlinedButton\] == self/);
 assert.match(s,/!self.panel.isKeyWindow\) return nil/);
 assert.match(s,/if \(NSPointInRect\(position, button.visibleRect\)\) return button;/);
});
test('scroll and keyboard focus refresh all row decorations',()=>{
 assert.match(s,/NSViewBoundsDidChangeNotification object:scroll.contentView/);
 assert.match(s,/self.keyboardOutline = YES;[\s\S]*?\[self refreshOutline:nil\]/);
 assert.match(s,/NSWindowDidResignKeyNotification object:owner/);
 assert.match(s,/removeObserver:self/);
});
test('overflow has an explicit cue, not reduced rows',()=>{
 assert.match(s,/std::min\(all, rowHeight \* 7\)/);
 assert.match(s,/overflowFootnote = all > visible \? 18 : 0/);
 assert.match(s,/Scroll to see more apps/);
});

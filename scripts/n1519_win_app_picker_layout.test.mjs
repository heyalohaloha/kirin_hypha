import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const src = ['PostAppWinProductOwner.h', 'PostAppWinPickerMenu.h']
    .map((file) => readFileSync(new URL(`../juce_shell/src/app_compare/${file}`, import.meta.url), 'utf8')).join('\n');
const options = src.slice(src.indexOf('const auto initial = keyboard.highlight()'), src.indexOf('menu.showMenuAsync'));

test('Windows app popup prefers the upper work area for a rectangle, without changing the chosen row or focus owner', () => {
    assert.match(options, /withInitiallySelectedItem \(initial\)[\s\S]*withItemThatMustBeVisible \(initial\)/);
    assert.match(options, /withTargetScreenArea \(\{ point\.x, point\.y, 1, 1 \}\)[\s\S]*PopupDirection::upwards/);
    assert.match(options, /anchor->isShowing\(\)[\s\S]*anchor->getPeer\(\)->isFocused\(\)[\s\S]*withTargetComponent \(anchor\)/);
    assert.match(src, /menu\.addItem \(n \+ 1, hypha::i18n::tr \("Cancel"\)\)/);
});

// JUCE 4f43011b96 MenuWindow::calculateWindowPos, rectangle branch.
// This is a layout contract, not a native menu/screen runner.
function rectMenuY(area, target, height) {
    const above = target.top - area.top;
    const below = area.bottom - target.bottom;
    const menu = Math.min(height, area.bottom - area.top - 24);
    const y = menu < above - 30 || above >= below ? target.top - menu : target.bottom;
    return [Math.max(area.top + 1, Math.min(area.bottom - (menu + 6), y)), menu];
}
for (const [name, a, t, height, expected] of [
    ['bottom APP anchor', {top: 0, bottom: 736}, {top: 680, bottom: 711}, 156, [524,156]],
    ['fallback pixel for cursor', {top: 50, bottom: 586}, {top: 550, bottom: 551}, 156, [394,156]],
    ['negative work area on second display', {top: -600, bottom: 0}, {top: -56, bottom: -35}, 132, [-188,132]],
    ['top anchor has more room below', {top: 0, bottom: 540}, {top: 8, bottom: 30}, 156, [30,156]],
    ['too many rows stays in available area, not all rows visible', {top: 0, bottom: 180}, {top: 146, bottom: 174}, 440, [1,156]],
]) {
    test(name, () => {
        const [y, h] = rectMenuY(a, t, height);
        assert.deepEqual([y,h], expected);
        assert(y >= a.top && y+h <= a.bottom);
    });
}

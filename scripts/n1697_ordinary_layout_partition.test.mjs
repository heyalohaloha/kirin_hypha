import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read=p=>readFileSync(new URL('../juce_shell/'+p,import.meta.url),'utf8');
const checks=read('tests/EditorProductChecks.h');
const main=read('tests/editor_surface_product_test.cpp');
const cmake=read('cmake/LocalBlind.cmake');
const label=read('cmake/NativeTestLabels.cmake');

test('before and after ordinary language coverage keeps all three checks per cell', () => {
    const body=checks.slice(checks.indexOf('inline void verifyLanguageSwitch'),
                            checks.indexOf('inline void verifyMagnifiedEditor'));
    assert.deepEqual([...body.matchAll(/require\s*\([\s\S]*?,\s*"([^"]+)"\);/g)].map(m=>m[1]), [
      'the shipping editor opens','an open editor draws the new language','switching back draws exactly what it drew'
    ]);
    assert.match(body,/const std::array presets \{ observatory::sizePresets\[0\], observatory::sizePresets\[1\],\s+observatory::sizePresets\.back\(\) \}/);
    assert.deepEqual([...body.matchAll(/std::pair\s*\{\s*observatory::Domain::(\w+),/g)].map(m=>m[1]),
      ['level','time','frequency','space','reference']);
    assert.match(body,/if \(! ordinary_layout::includes \(slice, size, page\)\) continue;/);
    assert.match(body,/snapshot\(\); \/\/ the first paint builds/);
});
test('the surface test no longer runs the moved checks; the five tests together run all of them', () => {
    const dispatch=read('tests/EditorOrdinaryLayoutPartition.h');
    const slices=read('tests/EditorOrdinaryLayoutSlices.h');
    assert.match(checks,/verifyLanguageSwitch \(const ordinary_layout::Slice& slice = ordinary_layout::full\)/);
    assert.doesNotMatch(main,/verifyMagnifiedEditor|verifyResizeGrip|verifyLanguageSwitch/);
    assert.match(dispatch,/else return EXIT_FAILURE;/);
    assert.match(dispatch,/if \(option\.substr \(0, prefix\.size\(\)\) != prefix\) return std::nullopt;/);
    assert.match(dispatch,/verifyLanguageSwitch \(\*slice\);/);
    assert.match(dispatch,/else if \(option == "resize"\)\s*\{\s*verifyMagnifiedEditor\(\);\s+verifyResizeGrip\(\);\s*\}/);
    const names=[...slices.matchAll(/\{ "(language-[a-z-]+)",/g)].map(m=>m[1]);
    const registered=cmake.match(/foreach\(slice ([^)]+)\)\s+add_test\(NAME kirin_editor_ordinary_/)[1].split(' ');
    assert.deepEqual(registered,[...names,'resize']);
});
test('the five tests are always registered, keep the 360s limit and are in the release inventory', () => {
    assert.doesNotMatch(cmake,/KIRIN_TEST_ORDINARY_EDITOR_LAYOUT_SLICES/);
    assert.match(cmake,/TIMEOUT 360 RESOURCE_LOCK kirin_editor_layout_review/);
    assert.match(cmake,/set_tests_properties\(kirin_editor_surface_product PROPERTIES TIMEOUT 360\)/);
    assert.match(label,/elseif\(test MATCHES "\(ui_\|editor_\|shortcut\|text\|visual\|attack\)"\)\s+set\(domain ui\)/);
    const release=read('../scripts/test_release_source.sh');
    assert.match(cmake,/add_test\(NAME kirin_editor_layout_slice_coverage COMMAND KirinLayoutSliceCoverage\)/);
    assert.match(release,/kirin_editor_ordinary_\(language-small\|language-middle\|language-large-meters\|language-large-analysis\|resize\)\|kirin_editor_layout_slice_coverage/);
    assert.match(release,/\n  KirinLayoutSliceCoverage\n/);
});
test('Windows CI builds and runs the moved checks too', () => {
    const ci=read('../.github/workflows/ci.yml');
    assert.match(ci,/KirinEditorSurfaceProductTests KirinLayoutSliceCoverage /);
    assert.match(ci,/kirin_editor_surface_product\|kirin_editor_ordinary_\.\*\|kirin_editor_layout_slice_coverage\|/);
});

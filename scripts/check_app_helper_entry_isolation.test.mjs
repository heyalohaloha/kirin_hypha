import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

test('product and inert APP helper exclude the opt-in standalone QA entry', () => {
  const read = file => readFileSync(new URL('../juce_shell/' + file, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
  const sharedTarget = read('tools/app_compare_mac/HelperTarget.cmake');
  const standalone = read('tools/app_compare_mac/CMakeLists.txt');
  const main = read('tools/app_compare_mac/HelperMain.mm');
  assert.doesNotMatch(sharedTarget, /HYPHA_APP_LEGACY_QA_TARGET/);
  assert.doesNotMatch(read('CMakeLists.txt'), /HYPHA_APP_LEGACY_QA_TARGET/);
  assert.match(standalone, /option\(KIRIN_HYPHA_STANDALONE_APP_QA [^\n]+ OFF\)/);
  assert.match(standalone, /CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND KIRIN_HYPHA_STANDALONE_APP_QA/);
  assert.match(standalone, /OUTPUT_NAME HyphaAppHelperQA\s+MACOSX_BUNDLE_GUI_IDENTIFIER com\.kirinmastering\.hypha\.apphelper\.qa/);
  assert.match(main, /#if defined\(HYPHA_APP_LEGACY_QA_TARGET\) && defined\(HYPHA_APP_NATIVE_ADMISSION_TARGET\)\s*#error/);
  assert.match(main, /#if defined\(HYPHA_APP_LEGACY_QA_TARGET\)\s*@interface AppHelperDelegate[\s\S]+?@end\s*#endif\s*int main/);
  assert.match(main, /#if defined\(HYPHA_APP_LEGACY_QA_TARGET\)\s*const auto options=mac::parseQaLaunch[\s\S]+?#else\s*return 78;/);
});

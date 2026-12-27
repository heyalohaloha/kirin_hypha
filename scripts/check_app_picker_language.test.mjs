import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';

const read = name => fs.readFileSync(new URL(`../juce_shell/${name}`, import.meta.url), 'utf8');

test('POST hands the helper the screen language and nothing else', () => {
  const launch = read('src/app_compare/PostHelperMacLaunch.cpp');
  assert.match(launch, /environment\[\] \{const_cast<char\*>\(postHelperLanguageEntry\(\s*i18n::current\(\) == i18n::Language::japanese\)\), nullptr\}/);
  const shared = read('src/app_compare/PostHelperLanguage.h');
  assert.match(shared, /"HYPHA_APP_LANGUAGE=ja" : "HYPHA_APP_LANGUAGE=en"/);
});

test('every picker word goes through the screen language', () => {
  const rows = read('tools/app_compare_mac/ProductPickerRows.h');
  const sheet = read('tools/app_compare_mac/ProductPickerSheet.h');
  assert.ok(rows.indexOf('#include "PickerLanguage.h"') >= 0
    && rows.indexOf('#include "PickerLanguage.h"') < rows.indexOf('NSLocalizedString('));
  assert.ok(sheet.indexOf('#include "ProductPickerRows.h"') < sheet.indexOf('NSLocalizedString('));
  assert.match(read('tools/app_compare_mac/PickerLanguage.h'), /#define NSLocalizedString\(key, comment\) hypha::app_compare::mac::pickerText \(key\)/);
});

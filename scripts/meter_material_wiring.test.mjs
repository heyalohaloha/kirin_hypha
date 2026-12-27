import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const source = name => readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');

test('meter material is offered in Display, immediately applied to the needle view', () => {
  const menu = source('PluginEditorOperations.cpp');
  assert.match(menu, /addSectionHeader \("Display"\)[\s\S]*meter_material::addMenu \(menu,[\s\S]*?return menu;/);
  assert.match(menu, /if \(liveBlindOpen \|\| localBlindOpen\) return;[\s\S]*meter_material::menuChoice \(result\)[\s\S]*observatoryView\.setMeterMaterial/);
  assert.doesNotMatch(menu, /setMeterMaterialPreference|notifyHostForMeterMaterial|withNonParameterStateChanged/);
  assert.match(source('PluginEditorLifecycle.cpp'), /syncLanguage\(\);[\s\S]*observatoryView\.setMeterMaterial/);
  assert.match(source('HyphaObservatoryVu.cpp'), /hybrid_vu::State state \{[\s\S]*?vuCalibration\(\), true, meterMaterial\(\)/);
  assert.doesNotMatch(source('PluginProcessorState.cpp'), /meter_material|MeterMaterial/);
  assert.doesNotMatch(source('ProcessorAudioCallback.h'), /meter_material|MeterMaterial/);
});

test('needle-face caches rebuild on material changes and the default remains glass', () => {
  assert.match(source('HyphaVuLayerCache.h'), /material != state\.material/);
  assert.match(source('HyphaLuFace.cpp'), /backdropMaterial != state\.material/);
  assert.match(source('HyphaHybridVuPainter.h'), /meter_material::Material material = meter_material::Material::glass;/);
});

test('every operations MENU leaf has its own ID, including hidden and nested entries', () => {
  const header = source('PluginEditor.h'), operations = source('PluginEditorOperations.cpp') + source('PluginEditorDeviceBufferSizes.h');
  const live = source('PluginEditorLiveBlind.cpp').split('::addLiveCompareMenu (')[1].split('::handleLiveCompareMenu (')[0];
  const display = source('HyphaDisplaySettings.h'), material = source('HyphaMeterMaterialMenu.h');
  const ids = new Map(), numbers = new Map();
  for (const file of [header, operations, display, material, source('HyphaFeedbackLink.h')])
    for (const [, key, value] of file.matchAll(/\b(\w+(?:Action|First))\s*=\s*(\d+)\b/g))
      numbers.set(key, Number(value));
  for (const [, key, value] of source('measure/AutoComparisonEditor.h').matchAll(/\b(compareAuto\w+)\s*=\s*(\d+)\b/g))
    numbers.set(key, Number(value));
  function reserve(id, owner) {
    assert.ok(Number.isSafeInteger(id) && id > 0, 'unknown MENU ID: ' + owner);
    assert.ok(!ids.has(id), owner + ' collides with ' + ids.get(id) + ': ' + id);
    ids.set(id, owner);
  }
  function leaves(body, owner, alternatives = []) {
    const seen = new Set();
    for (const [, key] of body.matchAll(/\baddItem \((?:menu, )?([\w:]+),/g)) {
      const id = Number(key) || numbers.get(key.split('::').pop());
      if (seen.has(id) && alternatives.includes(id)) {
        alternatives.splice(alternatives.indexOf(id), 1);
        continue;
      }
      reserve(id, owner + ' ' + key);
      seen.add(id);
    }
    assert.ok(seen.size, owner);
    assert.deepEqual(alternatives, []);
  }
  // U07Q and regular builds each compile exactly one SIGNAL start item.
  // Count both inventories independently so an unrelated collision still fails.
  const startVariants = /#if defined \(KIRIN_HYPHA_U07Q\)\s*(menu\.addItem \(signalStartAction,[^;]+;)\s*#else\s*(menu\.addItem \(signalStartAction,[^;]+;)\s*#endif/;
  assert.match(operations, startVariants);
  leaves(operations.replace(startVariants, '$1'), 'Operations', [21]);
  const u07q = new Map(ids);
  ids.clear();
  leaves(operations.replace(startVariants, '$2'), 'Operations', [21]);
  assert.deepEqual(ids, u07q);
  leaves(live, 'LISTEN', [40]);
  leaves(source('PluginEditorLanguage.cpp'), 'Language');
  leaves(material, 'Meter');
  const fields = display.match(/enum Field \{ ([^}]+), fieldCount/)[1].split(', ');
  assert.match(display, /options\.addItem \(firstAction \+ field \* 10 \+ choice,/);
  for (let i = 0; i < fields.length * 10; ++i) reserve(numbers.get('firstAction') + i, 'Display');
  const places = header.match(/enum class OsTrialMenuPlace \{ ([^}]+), count/)[1].split(', ');
  assert.match(source('PluginEditorInformation.cpp'), /menu\.addItem \(osTrialMenuFirst \+ static_cast<int> \(place\)/);
  places.forEach((name, i) => reserve(numbers.get('osTrialMenuFirst') + i, name));
  // AUTO の比較の 2 項目は別の関数が足す。番号が他と重ならないことを一緒に数える。
  assert.match(operations, /appendAutoComparisonMenu \(menu, compareAutoPin, compareAutoView\);/);
  for (const name of ['compareAutoPin', 'compareAutoView']) reserve(numbers.get(name), 'AUTO comparison ' + name);
  // stoppedall: one ID per listed device-buffer size (the "last choice" item is a plain leaf above).
  const sizes = source('signal/ConfirmedDeviceBuffer.h').match(/choices \{([^}]+)\}/)[1].split(',').length;
  assert.match(operations, /sizes\.addItem \(deviceBufferMenuFirst \+ static_cast<int> \(i\),/);
  for (let i = 0; i < sizes; ++i) reserve(numbers.get('deviceBufferMenuFirst') + i, 'Device buffer ' + i);
  // Sizes made from the arriving blocks (e.g. 528) have their own IDs.
  assert.match(operations, /sizes\.addItem \(deviceBufferOfferedFirst \+ static_cast<int> \(i\),/);
  for (let i = numbers.get('deviceBufferOfferedFirst'); i <= numbers.get('deviceBufferOfferedLast'); ++i)
    reserve(i, 'Device buffer offered ' + i);
  assert.match(operations, /static_assert \(disjointMenuRanges \(ranges\)/);
});

test('the Japanese and English MENU returns are language-only, never SIGNAL commands', () => {
  const menu = source('PluginEditorOperations.cpp'), language = source('PluginEditorLanguage.cpp');
  const handler = menu.split('::handleOperationsMenu (int result)')[1];
  const call = 'menu.showMenuAsync (options';
  const start = menu.indexOf(call);
  assert.notEqual(start, -1, 'find the current menu callback bound to its device buffer offer');
  const callback = menu.slice(start).split('});')[0];
  const routes = menu.split('KirinHyphaEditor::operationsMenuRoute (int result)')[1].split('\n}\n')[0];
  assert.match(routes, /\{ languageEnglishAction, languageJapaneseAction, MenuRoute::language \}/);
  assert.match(routes, /\{ signalStartAction, signalReleaseAction, MenuRoute::signal \}/);
  assert.match(routes, /\{ hypha::level_split::firstAction, hypha::level_split::lastAction, MenuRoute::ordinary \}/);
  assert.match(routes, /result >= range\.first && result <= range\.last/);
  assert.match(callback, /operationsMenuRoute \(result\);\s*if \(found < 0\) return;/);
  assert.match(callback, /if \(route == MenuRoute::language\)\s*\{\s*safe->handleOperationsMenu \(result\);[^\n]*\s*return;\s*\}/);
  assert.match(callback, /if \(route == MenuRoute::signal\)[^}]*safe->requestSignal \(/);
  assert.equal((callback.match(/requestSignal \(/g) || []).length, 1);
  assert.match(handler, /if \(handleLanguageMenu \(result\)\) return;/);
  assert.doesNotMatch(handler + language, /requestSignal|handleSignalUserAction/);
  assert.match(language, /languages\.addItem \(languageJapaneseAction, .*日本語/);
  assert.match(language, /result == languageJapaneseAction \? hypha::i18n::Language::japanese/);
  assert.match(language, /setCurrent \(language\);[\s\S]*?syncLanguage\(\);/);
});

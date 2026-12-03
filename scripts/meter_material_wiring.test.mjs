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
  assert.match(source('HyphaObservatoryVu.cpp'), /const hybrid_vu::State state \{[\s\S]*?vuCalibration\(\), true, meterMaterial\(\)/);
  assert.doesNotMatch(source('PluginProcessorState.cpp'), /meter_material|MeterMaterial/);
  assert.doesNotMatch(source('ProcessorAudioCallback.h'), /meter_material|MeterMaterial/);
});

test('needle-face caches rebuild on material changes and the default remains glass', () => {
  assert.match(source('HyphaVuLayerCache.h'), /material != state\.material/);
  assert.match(source('HyphaLuFace.cpp'), /backdropMaterial != state\.material/);
  assert.match(source('HyphaHybridVuPainter.h'), /meter_material::Material material = meter_material::Material::glass;/);
});

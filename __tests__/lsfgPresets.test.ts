import {expect, test} from '@jest/globals';
import {missingFile, type ModelFiles} from '../src/common/lsfgFiles';
import type {Settings} from '../src/store/settingStore';
import {
  currentPreset,
  lsfgPresets,
  presetOptions,
  recommendPreset,
} from '../src/common/lsfgPresets';

test('presets stay opt-in and match the controls, including manual overrides', () => {
  for (const preset of lsfgPresets) {
    const settings = {
      ...preset.values,
      smart_frame_generation: false,
    } as Settings;
    expect(currentPreset(settings)?.id).toBe(preset.id);
    expect(settings.stream_fps).toBe(0);
    expect(settings.framegen_multiplier).toBe(2);
    expect(settings.smart_frame_generation).toBe(false);
    expect(currentPreset({...settings, stream_fps: 60})).toBeUndefined();
  }
  expect(
    lsfgPresets.map(p => [
      p.values.framegen_model,
      p.values.framegen_quality,
      p.values.framegen_guard,
    ]),
  ).toEqual([
    [1, 0, 2],
    [0, 1, 0],
    [0, 2, 1],
  ]);
});

const empty: ModelFiles = {
  steam: false,
  classic: false,
  dedicated: false,
  preference: 'AUTO',
};
const bothModels = {...empty, steam: true, classic: true};

test('one Steam file may support both models, independent of the dedicated import', () => {
  expect(missingFile(empty, true)).toBe('Lossless.dll');
  expect(missingFile(bothModels, false)).toBeNull();
  expect(missingFile(bothModels, true)).toBeNull();
  expect(missingFile(bothModels, true, 'VULKAN')).toBe('lsfg-vk.dll');
  expect(missingFile({...empty, dedicated: true}, true, 'CLASSIC')).toBe(
    'Lossless.dll',
  );
  expect(missingFile({...empty, steam: true}, true)).toBe('lsfg-vk.dll');
  expect(missingFile({...empty, dedicated: true}, false)).toBe('Lossless.dll');
  expect(recommendPreset({overloaded: true, files: bothModels})).toBe('compat');
  expect(
    recommendPreset({
      overloaded: true,
      files: {...bothModels, preference: 'VULKAN'},
    }),
  ).toBe('balanced');
});

test('recommendation uses available DLLs, measured load then API level', () => {
  expect(recommendPreset({vulkan12: false, files: empty})).toBe('compat');
  expect(recommendPreset({vulkan12: true})).toBe('balanced');
  expect(recommendPreset({vulkan12: true, overloaded: true})).toBe('compat');
  expect(recommendPreset({vulkan12: false, overloaded: false})).toBe(
    'balanced',
  );
  expect(
    recommendPreset({vulkan12: true, files: {...empty, dedicated: true}}),
  ).toBe('compat');
  expect(
    recommendPreset({overloaded: true, files: {...empty, steam: true}}),
  ).toBe('balanced');
  const options = presetOptions(key => key, {
    files: {...bothModels, dedicated: true},
    overloaded: true,
  });
  expect(
    options.filter(p => p.text.includes('LsfgRecommended')).map(p => p.value),
  ).toEqual(['compat']);
});

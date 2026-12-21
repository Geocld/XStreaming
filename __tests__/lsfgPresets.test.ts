import {expect, test} from '@jest/globals';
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

test('recommendation uses available DLLs, measured load then API level', () => {
  expect(recommendPreset({vulkan12: false, imported: ''})).toBe('compat');
  expect(recommendPreset({vulkan12: true})).toBe('balanced');
  expect(recommendPreset({vulkan12: true, overloaded: true})).toBe('compat');
  expect(recommendPreset({vulkan12: false, overloaded: false})).toBe(
    'balanced',
  );
  expect(recommendPreset({vulkan12: true, imported: 'lsfg-vk.dll'})).toBe(
    'compat',
  );
  expect(recommendPreset({overloaded: true, imported: 'Lossless.dll'})).toBe(
    'balanced',
  );
  const options = presetOptions(key => key, {
    imported: 'Lossless.dll · lsfg-vk.dll',
    overloaded: true,
  });
  expect(
    options.filter(p => p.text.includes('LsfgRecommended')).map(p => p.value),
  ).toEqual(['compat']);
});

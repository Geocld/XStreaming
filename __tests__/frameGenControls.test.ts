import {expect, test} from '@jest/globals';
import {
  frameGenProfile,
  nextGuard,
  displayedGuard,
} from '../src/common/frameGenControls';
import {frameGenSettings} from '../src/common/settings/framegen';
import type {ModelFiles} from '../src/common/lsfgFiles';

const dual: ModelFiles = {
  steam: true,
  dedicated: false,
  classic: true,
  preference: 'AUTO',
};
const both = {...dual, dedicated: true};
const translate = (key: string) => key;

test.each(['wfg_fast', 'wfg_balance'] as const)(
  '%s only offers shared settings',
  engine => {
    for (const model of [0, 1]) {
      const profile = frameGenProfile(engine, model, both);
      const items = frameGenSettings(profile, engine, translate);
      expect(items.map(item => item.name)).toEqual([
        'smart_frame_generation',
        'framegen_backend',
        'stream_fps',
      ]);
      expect(items.map(item => item.description).join(' ')).not.toMatch(
        /lsfg|dll/i,
      );
      expect(items[1].description).toContain('2×');
    }
  },
);

test('Auto follows actual 3.1 fallback, without changing 4.0 settings', () => {
  expect(frameGenProfile('lsfg', 1, dual)).toBe('classic');
  expect(frameGenProfile('lsfg', 1, both)).toBe('vulkan31');
  expect(frameGenProfile('lsfg', 1, both, true)).toBe('classic');
  expect(frameGenProfile('lsfg', 1, {...both, preference: 'CLASSIC'})).toBe(
    'classic',
  );
  expect(frameGenProfile('lsfg', 1, {...both, preference: 'VULKAN'})).toBe(
    'vulkan31',
  );
  expect(frameGenProfile('lsfg', 0, dual, true)).toBe('lsfg4');
});

test.each(['classic', 'lsfg4', 'vulkan31'] as const)(
  '%s only shows effective controls',
  profile => {
    const items = frameGenSettings(profile, 'lsfg', translate);
    const names = items.map(item => item.name);
    expect(names).toEqual(
      expect.arrayContaining([
        'framegen_model',
        'smart_frame_generation_dll',
        'framegen_quality',
        'framegen_guard',
        'lsfg_preset',
        'stream_fps',
        'framegen_multiplier',
      ]),
    );
    expect(names.includes('framegen_precision')).toBe(profile !== 'classic');
    const pyramid = items.find(item => item.name === 'framegen_pyramid');
    if (profile === 'classic') {
      expect(pyramid).toBeUndefined();
    } else {
      expect(pyramid?.description).toBe('PyramidHelp');
      expect(pyramid?.data?.map(item => item.value)).toEqual([0, 1, 2]);
    }
    const guard = items.find(item => item.name === 'framegen_guard');
    const choices = profile === 'vulkan31' ? [0, 2, 1] : [0, 1];
    expect(guard?.data?.map(item => item.value)).toEqual(choices);
    expect(displayedGuard(profile, 2)).toBe(choices[1]);
    choices.forEach((value, i) => {
      expect(nextGuard(profile, value)).toBe(choices[(i + 1) % choices.length]);
    });
    expect(
      items.find(item => item.name === 'framegen_model')?.description,
    ).toContain(profile === 'lsfg4' ? 'LsfgQualityModel' : 'LsfgCompatModel');
  },
);

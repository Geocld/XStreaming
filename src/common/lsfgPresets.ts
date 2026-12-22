import {missingFile, type ModelFiles} from './lsfgFiles';
import type {Settings} from '../store/settingStore';

const base = {
  stream_fps: 0,
  framegen_multiplier: 2,
  framegen_precision: 1,
  framegen_pyramid: 0,
};

export const DEFAULT_LSFG_PRESET_ID = 'compat';

export const lsfgPresets = [
  {
    id: 'compat',
    label: 'LsfgCompat',
    values: {
      ...base,
      framegen_model: 1,
      framegen_quality: 0,
      framegen_guard: 2,
    },
  },
  {
    id: 'balanced',
    label: 'FrameGenBalanced',
    values: {
      ...base,
      framegen_model: 0,
      framegen_quality: 1,
      framegen_guard: 0,
    },
  },
  {
    id: 'quality',
    label: 'FrameGenQuality',
    values: {
      ...base,
      framegen_model: 0,
      framegen_quality: 2,
      framegen_guard: 1,
    },
  },
] as const;

export function currentPreset(settings: Settings) {
  return lsfgPresets.find(preset =>
    Object.entries(preset.values).every(
      ([key, value]) => settings[key as keyof Settings] === value,
    ),
  );
}

type Hints = {vulkan12?: boolean; overloaded?: boolean; files?: ModelFiles};

// An actual 4.0 timing sample takes precedence over the advertised API.
export function recommendPreset(hints: Hints) {
  if (hints.files) {
    const legacy = !missingFile(hints.files, true);
    if (legacy !== hints.files.steam) return legacy ? 'compat' : 'balanced';
  }
  const preferCompatibility = hints.overloaded ?? !hints.vulkan12;
  return preferCompatibility ? 'compat' : 'balanced';
}

export function presetOptions(t: (key: string) => string, hints: Hints) {
  const recommended = recommendPreset(hints);
  return lsfgPresets.map(({id, label, values}) => ({
    value: id,
    text: [
      t(label),
      values.framegen_model ? '3.1' : '4.0',
      [75, 85, 100][values.framegen_quality] + '%',
      ...(id === recommended ? [t('LsfgRecommended')] : []),
    ].join(' · '),
  }));
}

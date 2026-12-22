import {
  normalizeFrameGenBackend,
  type FrameGenBackend,
} from './frameGenBackend';
import type {ModelFiles} from './lsfgFiles';

// Each renderer opts into the controls it actually implements.
const shared = ['smart_frame_generation', 'framegen_backend', 'stream_fps'];
const lsfg = [
  ...shared,
  'lsfg_preset',
  'smart_frame_generation_dll',
  'framegen_model',
  'framegen_multiplier',
  'framegen_quality',
  'framegen_guard',
];
const configurable = [...lsfg, 'framegen_precision', 'framegen_pyramid'];
const controls = {
  wfg: shared,
  classic: lsfg,
  vulkan31: configurable,
  lsfg4: configurable,
};
export type FrameGenProfile = keyof typeof controls;

const profiles: Record<FrameGenBackend, FrameGenProfile> = {
  wfg_balance: 'wfg',
  wfg_fast: 'wfg',
  lsfg: 'lsfg4',
};

export function frameGenProfile(
  backend: unknown,
  model: number,
  files?: ModelFiles,
  activeClassic?: boolean,
): FrameGenProfile {
  const engine = normalizeFrameGenBackend(backend);
  if (engine !== 'lsfg' || model !== 1) return profiles[engine];
  const classic =
    activeClassic ??
    (files?.preference === 'CLASSIC' ||
      (files?.preference === 'AUTO' && files.classic && !files.dedicated));
  return classic ? 'classic' : 'vulkan31';
}

export function supportsControl(profile: FrameGenProfile, name: string) {
  return controls[profile].includes(name);
}

// Only the dedicated Vulkan path implements distinct Lite and Full guards.
export function guardChoices(profile: FrameGenProfile) {
  return profile === 'vulkan31' ? [0, 2, 1] : [0, 1];
}

export function displayedGuard(profile: FrameGenProfile, guard: number) {
  return guard === 2 && profile !== 'vulkan31' ? 1 : guard;
}

export function nextGuard(profile: FrameGenProfile, guard: number) {
  const values = guardChoices(profile);
  return values[
    (values.indexOf(displayedGuard(profile, guard)) + 1) % values.length
  ];
}

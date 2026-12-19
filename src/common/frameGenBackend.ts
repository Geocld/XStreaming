export const FRAME_GEN_BACKENDS = ['lsfg', 'wfg_balance', 'wfg_fast'] as const;

export type FrameGenBackend = (typeof FRAME_GEN_BACKENDS)[number];

export const DEFAULT_FRAME_GEN_BACKEND: FrameGenBackend = 'lsfg';
// 0 is an explicit request for automatic selection.
export const DEFAULT_FRAME_GEN_MULTIPLIER = 2;

export const normalizeFrameGenBackend = (value: unknown): FrameGenBackend =>
  FRAME_GEN_BACKENDS.includes(value as FrameGenBackend)
    ? (value as FrameGenBackend)
    : DEFAULT_FRAME_GEN_BACKEND;

export const isWfgBackend = (value: unknown): boolean =>
  normalizeFrameGenBackend(value) !== DEFAULT_FRAME_GEN_BACKEND;

export const frameGenBackendKey = (backend: FrameGenBackend) => {
  if (backend === 'wfg_balance') return 'FrameGenBackendWfgBalance';
  if (backend === 'wfg_fast') return 'FrameGenBackendWfgFast';
  return 'FrameGenBackendLsfg';
};

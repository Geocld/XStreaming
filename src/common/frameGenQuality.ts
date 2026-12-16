// Values match FrameGenQuality.fromSetting in the Android renderer.
export const DEFAULT_FRAME_GEN_QUALITY = 1;

export const frameGenQualityKeys = [
  'FrameGenPerformance',
  'FrameGenBalanced',
  'FrameGenQuality',
] as const;

export const frameGenQualityKey = (value: number) =>
  frameGenQualityKeys[value] ?? frameGenQualityKeys[DEFAULT_FRAME_GEN_QUALITY];

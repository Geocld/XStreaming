// Values match FrameGenQuality.fromSetting in the Android renderer.
export const frameGenQualityKeys = [
  'FrameGenPerformance',
  'FrameGenBalanced',
  'FrameGenQuality',
] as const;

export const frameGenQualityKey = (value: number) =>
  frameGenQualityKeys[value] ?? frameGenQualityKeys[0];

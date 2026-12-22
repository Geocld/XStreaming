export type ImageEnhancementMode = 'off' | 'sharp' | 'natural';

export const DEFAULT_IMAGE_ENHANCEMENT_MODE: ImageEnhancementMode = 'off';

export const normalizeImageEnhancementMode = (
  value: unknown,
  legacyEnabled?: unknown,
): ImageEnhancementMode => {
  if (value === 'sharp' || value === 'natural' || value === 'off') {
    return value;
  }
  return legacyEnabled === true || legacyEnabled === 'true'
    ? 'natural'
    : DEFAULT_IMAGE_ENHANCEMENT_MODE;
};

export const imageEnhancementLabelKey = (mode: ImageEnhancementMode) => {
  if (mode === 'sharp') return 'ImageEnhancementSharp';
  if (mode === 'natural') return 'ImageEnhancementNatural';
  return 'Disable';
};

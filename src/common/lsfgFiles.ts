export type Backend31 = 'AUTO' | 'VULKAN' | 'CLASSIC';

export type ModelFiles = {
  steam: boolean;
  classic: boolean;
  dedicated: boolean;
  preference: Backend31;
};

export function missingFile(
  files: ModelFiles | undefined,
  legacy: boolean,
  preference: Backend31 = files?.preference ?? 'AUTO',
) {
  if (!legacy) return files?.steam ? null : 'Lossless.dll';
  if (preference !== 'CLASSIC' && files?.dedicated) return null;
  if (preference !== 'VULKAN' && files?.classic) return null;
  return preference === 'VULKAN' || (preference === 'AUTO' && files?.steam)
    ? 'lsfg-vk.dll'
    : 'Lossless.dll';
}

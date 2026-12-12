export function streamDimensions(resolution: number) {
  const height = resolution === 1440 ? 1440 : resolution === 720 ? 720 : 1080;
  const width = (height * 16) / 9;
  return {
    horizontal: width,
    vertical: height,
    preferredWidth: width,
    preferredHeight: height,
    safeAreaLeft: 0,
    safeAreaTop: 0,
    safeAreaRight: width,
    safeAreaBottom: height,
    supportsCustomResolution: true,
  };
}

export function streamOs(resolution: number) {
  if (resolution === 1081 || resolution === 1440) {
    return 'tizen';
  }
  return resolution === 1080 ? 'windows' : 'android';
}

export function formatStreamResolution(
  requested: number,
  received?: string,
  fsrOutput?: string,
  webFsr = false,
) {
  if (!received) return '';
  const size = received.replace(/\s*[xX×]\s*/, '×');
  const hq = requested === 1081 ? ' (HQ)' : '';
  const fallback =
    requested === 1440 && size !== '2560×1440' ? ' (1440p↓)' : '';
  const fsr = fsrOutput ? ` → FSR ${fsrOutput}` : webFsr ? ' (FSR)' : '';
  return `${size}${hq}${fallback}${fsr}`;
}

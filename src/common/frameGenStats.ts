type FrameCounters = {
  generatedFrameCount: number;
  postedFrameCount: number;
  uniqueCaptureCount: number;
};

export type FrameSample = FrameCounters & {timestampMs: number};

type NativeStats = Partial<FrameCounters> & {
  state?: string;
  failureReason?: string;
  multiplier?: number;
  kernel?: string;
  backend?: string;
  auto?: boolean;
  detectedFps?: number;
};

// Only supersede the WebRTC FPS if the renderer actually posted frames in
// this interval. Never carry a sample across a fallback or a context reset.
export function sampleFrameGeneration(
  stats: NativeStats | null,
  previous: FrameSample | null,
  timestampMs: number,
) {
  if (!stats || (stats.state && stats.state !== 'active')) {
    const failureReason = stats?.failureReason;
    return {sample: null, framegen: failureReason ? {failureReason} : null};
  }
  const sample = {
    timestampMs,
    generatedFrameCount: Number(stats.generatedFrameCount),
    postedFrameCount: Number(stats.postedFrameCount),
    uniqueCaptureCount: Number(stats.uniqueCaptureCount),
  };
  if (!Object.values(sample).every(n => Number.isFinite(n) && n >= 0)) {
    return {sample: null, framegen: null};
  }
  if (
    !previous ||
    timestampMs <= previous.timestampMs ||
    sample.generatedFrameCount < previous.generatedFrameCount ||
    sample.postedFrameCount <= previous.postedFrameCount ||
    sample.uniqueCaptureCount < previous.uniqueCaptureCount
  ) {
    return {sample, framegen: null};
  }
  const fps = (delta: number) =>
    Math.round((delta * 10000) / (timestampMs - previous.timestampMs)) / 10;
  return {
    sample,
    framegen: {
      ...stats,
      rawFps: fps(sample.uniqueCaptureCount - previous.uniqueCaptureCount),
      generatedFps: fps(
        sample.generatedFrameCount - previous.generatedFrameCount,
      ),
      totalFps: fps(sample.postedFrameCount - previous.postedFrameCount),
    },
  };
}

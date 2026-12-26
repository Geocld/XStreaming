import {isWfgBackend} from './frameGenBackend';

type FrameCounters = {
  generatedFrameCount: number;
  postedFrameCount: number;
  uniqueCaptureCount: number;
};

export type FrameSample = FrameCounters & {
  timestampMs: number;
  wfgInputFps?: number;
};

type NativeStats = Partial<FrameCounters> & {
  state?: string;
  failureReason?: string;
  multiplier?: number;
  limitReason?: 'processing' | 'queue' | 'refresh' | 'skipping' | null;
  kernel?: string;
  backend?: string;
  auto?: boolean;
  inputFps?: number;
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
  const sample: FrameSample = {
    timestampMs,
    generatedFrameCount: Number(stats.generatedFrameCount),
    postedFrameCount: Number(stats.postedFrameCount),
    uniqueCaptureCount: Number(stats.uniqueCaptureCount),
  };
  if (!Object.values(sample).every(n => Number.isFinite(n) && n >= 0)) {
    return {sample: null, framegen: null};
  }
  if (isWfgBackend(stats.backend)) {
    sample.wfgInputFps = stats.auto ? stats.detectedFps : stats.inputFps;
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
  // A 60 FPS menu can transition to 30 FPS gameplay mid-interval. Show
  // the new WFG mode immediately, but wait for a full interval for rates.
  if (
    sample.wfgInputFps !== undefined &&
    sample.wfgInputFps !== previous.wfgInputFps
  ) {
    return {sample, framegen: stats};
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

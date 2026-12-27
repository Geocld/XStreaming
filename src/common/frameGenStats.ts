import {isWfgBackend} from './frameGenBackend';

type FrameCounters = {
  generatedFrameCount: number;
  postedFrameCount: number;
  uniqueCaptureCount: number;
};

export type FrameSample = FrameCounters & {
  timestampMs: number;
  inputFps?: number;
  multiplier?: number;
  kernel?: string;
};

type NativeStats = Partial<FrameCounters> & {
  state?: string;
  failureReason?: string;
  multiplier?: number;
  displayHz?: number;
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
  const wfg = isWfgBackend(stats.backend);
  sample.inputFps = stats.auto ? stats.detectedFps : stats.inputFps;
  if (!wfg) {
    sample.multiplier = stats.multiplier;
    sample.kernel = stats.kernel;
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
  // A factor change can reuse the same GPU context without resetting its
  // counters. Show the new mode, but never mix rates from two different modes.
  if (
    sample.multiplier !== previous.multiplier ||
    sample.kernel !== previous.kernel ||
    sample.inputFps !== previous.inputFps
  ) {
    return {sample, framegen: stats};
  }
  const captures = sample.uniqueCaptureCount - previous.uniqueCaptureCount;
  const posts = sample.postedFrameCount - previous.postedFrameCount;
  // Posts include real and generated frames submitted to the surface. A
  // display may scan out fewer. Avoid ratios from short or stalled samples.
  const postedMultiplier =
    !wfg && captures >= 10 ? Math.round((posts * 10) / captures) / 10 : null;
  const fps = (delta: number) =>
    Math.round((delta * 10000) / (timestampMs - previous.timestampMs)) / 10;
  return {
    sample,
    framegen: {
      ...stats,
      ...(postedMultiplier !== null ? {postedMultiplier} : {}),
      rawFps: fps(captures),
      generatedFps: fps(
        sample.generatedFrameCount - previous.generatedFrameCount,
      ),
      totalFps: fps(posts),
    },
  };
}

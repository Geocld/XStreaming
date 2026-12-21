import {expect, test} from '@jest/globals';
import {sampleFrameGeneration} from '../src/common/frameGenStats';

const stats = {
  state: 'active',
  multiplier: 2,
  kernel: 'LSFG Vulkan',
  uniqueCaptureCount: 30,
  generatedFrameCount: 30,
  postedFrameCount: 60,
};
const first = sampleFrameGeneration(stats, null, 1000);

test.each(['wfg_fast', 'wfg_balance'])(
  '%s counts one full interval after switching from a 60 Hz menu to gameplay',
  backend => {
    const menu = {...stats, backend, auto: true, detectedFps: 60};
    const previous = sampleFrameGeneration(menu, null, 1000);
    const game = {
      ...menu,
      detectedFps: 30,
      postedFrameCount: 150,
      uniqueCaptureCount: 75,
      generatedFrameCount: 75,
    };
    const mixed = sampleFrameGeneration(game, previous.sample, 2000);
    expect(mixed.framegen).toEqual(game);
    const stable = sampleFrameGeneration(
      {
        ...game,
        postedFrameCount: 210,
        uniqueCaptureCount: 105,
        generatedFrameCount: 105,
      },
      mixed.sample,
      3000,
    );
    expect(stable.framegen).toMatchObject({
      detectedFps: 30,
      rawFps: 30,
      generatedFps: 30,
      totalFps: 60,
    });
    const manual = sampleFrameGeneration(
      {
        ...game,
        auto: false,
        detectedFps: 0,
        inputFps: 60,
        postedFrameCount: 240,
      },
      mixed.sample,
      3000,
    );
    expect(manual.framegen).not.toHaveProperty('rawFps');
  },
);

test('wait for actual output before replacing WebRTC FPS', () => {
  expect(first.framegen).toBeNull();
  expect(sampleFrameGeneration(stats, first.sample, 2000).framegen).toBeNull();
  expect(sampleFrameGeneration({}, first.sample, 2000).sample).toBeNull();
  expect(
    sampleFrameGeneration({...stats, postedFrameCount: 0}, first.sample, 2000)
      .framegen,
  ).toBeNull();
});

test.each(['failed', 'unsupported'])(
  'show %s reason without FG counters',
  state => {
    const failureReason = 'LSFG Vulkan · maxPerStageResources 128 < 226';
    const fallback = sampleFrameGeneration(
      {...stats, state, failureReason},
      first.sample,
      2000,
    );
    expect(fallback).toEqual({sample: null, framegen: {failureReason}});
    expect(
      sampleFrameGeneration(stats, fallback.sample, 3000).framegen,
    ).toBeNull();
  },
);

test('reset counters while waiting or bypassing', () => {
  for (const state of ['pending', 'bypass']) {
    expect(
      sampleFrameGeneration({...stats, state}, first.sample, 2000),
    ).toEqual({
      sample: null,
      framegen: null,
    });
  }
});

test('use actual deltas after recovery, including non-integral intervals', () => {
  const next = sampleFrameGeneration(
    {
      ...stats,
      postedFrameCount: 89,
      uniqueCaptureCount: 45,
      generatedFrameCount: 44,
    },
    first.sample,
    1500,
  );
  expect(next.framegen).toMatchObject({
    rawFps: 30,
    generatedFps: 28,
    totalFps: 58,
    kernel: 'LSFG Vulkan',
  });
});

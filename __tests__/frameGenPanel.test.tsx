import React from 'react';
import {expect, jest, test} from '@jest/globals';
import renderer, {act} from 'react-test-renderer';
import PerfPanel from '../src/components/PerfPanel';
import {sampleFrameGeneration} from '../src/common/frameGenStats';

jest.mock('react-native', () => ({
  StyleSheet: {create: (styles: object) => styles},
  View: 'View',
  NativeModules: {BatteryModule: {getBatteryLevel: async () => 60}},
}));
jest.mock('react-native-paper', () => ({Text: 'Text'}));
jest.mock('react-i18next', () => ({
  useTranslation: () => ({t: (s: string) => s}),
}));
jest.mock('../src/store/settingStore', () => ({
  getSettings: () => ({framegen_multiplier: 2, performance_style: true}),
}));
jest.mock('../src/common/settings/xcloud', () => ({
  getXcloudRegionFlag: () => '',
}));

test('panel shows WebRTC FPS and the Vulkan failure, then clears it on recovery', async () => {
  const failureReason = 'LSFG Vulkan · maxPerStageResources 128 < 226';
  const failed = sampleFrameGeneration(
    {state: 'failed', failureReason},
    null,
    0,
  );
  const render = (framegen: unknown) => (
    <PerfPanel performance={{fps: 29, framegen}} />
  );
  let panel!: renderer.ReactTestRenderer;
  await act(async () => {
    panel = renderer.create(render(failed.framegen));
  });
  try {
    const text = () => JSON.stringify(panel.toJSON());
    expect(text()).toContain('FPS: 29');
    expect(text()).toContain(failureReason);
    expect(text()).not.toContain('0.0 (0.0+0.0)');
    act(() =>
      panel.update(
        render({
          kernel: 'LSFG Vulkan',
          multiplier: 2,
          rawFps: 30,
          generatedFps: 29,
          totalFps: 59,
        }),
      ),
    );
    expect(text()).toContain('FPS: 59.0 (30.0+29.0)');
    expect(text()).not.toContain(failureReason);
  } finally {
    act(() => panel.unmount());
  }
});

import {expect, test} from '@jest/globals';
import {
  formatStreamResolution,
  streamDimensions,
  streamOs,
} from '../src/common/streamDimensions';

test.each([
  [720, 1280, 720, 'android'],
  [1080, 1920, 1080, 'windows'],
  [1081, 1920, 1080, 'tizen'],
  [1440, 2560, 1440, 'tizen'],
] as [number, number, number, string][])(
  'resolution %i uses consistent stream geometry',
  (mode, w, h, os) => {
    expect(streamOs(mode)).toBe(os);
    expect(streamDimensions(mode)).toEqual({
      horizontal: w,
      vertical: h,
      preferredWidth: w,
      preferredHeight: h,
      safeAreaLeft: 0,
      safeAreaTop: 0,
      safeAreaRight: w,
      safeAreaBottom: h,
      supportsCustomResolution: true,
    });
  },
);

test('shows actual video and the FSR draw target without repeating the request', () => {
  expect(formatStreamResolution(1440, '2560 X 1440', '3200×1800')).toBe(
    '2560×1440 → FSR 3200×1800',
  );
  expect(formatStreamResolution(1440, '2560x1440')).toBe('2560×1440');
  expect(formatStreamResolution(1440, '1920x1080')).toBe('1920×1080 (1440p↓)');
  expect(formatStreamResolution(1081, '1920x1080')).toBe('1920×1080 (HQ)');
  expect(formatStreamResolution(1440, '', '3200×1800')).toBe('');
});

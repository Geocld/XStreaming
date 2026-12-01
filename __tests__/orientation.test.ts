jest.mock('react-native-orientation-locker', () => ({}));
import {describe, expect, it, jest} from '@jest/globals';

import {normalizeScreenOrientation} from '../src/utils/orientation';

const landscapeWindow = {width: 1920, height: 1080};
const portraitWindow = {width: 1080, height: 1920};

describe('normalizeScreenOrientation', () => {
  it('drops PORTRAIT reported for a landscape window (Android TV ROTATION_0)', () => {
    expect(normalizeScreenOrientation('PORTRAIT', landscapeWindow)).toBe(
      'UNKNOWN',
    );
  });

  it('drops LANDSCAPE reported for a portrait window', () => {
    expect(normalizeScreenOrientation('LANDSCAPE-LEFT', portraitWindow)).toBe(
      'UNKNOWN',
    );
  });

  it('keeps values that match the window shape', () => {
    expect(normalizeScreenOrientation('PORTRAIT', portraitWindow)).toBe(
      'PORTRAIT',
    );
    expect(normalizeScreenOrientation('LANDSCAPE-RIGHT', landscapeWindow)).toBe(
      'LANDSCAPE-RIGHT',
    );
  });

  it('maps unknown input to UNKNOWN', () => {
    expect(normalizeScreenOrientation('FACE-UP', landscapeWindow)).toBe(
      'UNKNOWN',
    );
    expect(normalizeScreenOrientation(undefined, landscapeWindow)).toBe(
      'UNKNOWN',
    );
  });
});

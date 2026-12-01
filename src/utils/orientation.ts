import {Dimensions} from 'react-native';
import Orientation from 'react-native-orientation-locker';

/** Let Android decide rotation and show its rotation suggestion when applicable. */
export const enableSystemRotationSuggestions = () => {
  Orientation.unlockAllOrientations();
};

export type ScreenOrientation =
  | 'PORTRAIT'
  | 'PORTRAIT-UPSIDEDOWN'
  | 'LANDSCAPE-LEFT'
  | 'LANDSCAPE-RIGHT'
  | 'UNKNOWN';

const isPortraitValue = (orientation: ScreenOrientation) =>
  orientation === 'PORTRAIT' || orientation === 'PORTRAIT-UPSIDEDOWN';

/**
 * react-native-orientation-locker maps Surface.ROTATION_0 to 'PORTRAIT'
 * unconditionally. On devices whose natural orientation is landscape (Android
 * TV, many tablets) ROTATION_0 is landscape, so the reported value is off by
 * 90 degrees and restoring it would lock the app to portrait. When the value
 * disagrees with the actual window shape, report 'UNKNOWN' so callers unlock
 * instead of locking to the wrong orientation.
 */
export const normalizeScreenOrientation = (
  orientation: string | null | undefined,
  window: {width: number; height: number} = Dimensions.get('window'),
): ScreenOrientation => {
  switch (orientation) {
    case 'PORTRAIT':
    case 'PORTRAIT-UPSIDEDOWN':
    case 'LANDSCAPE-LEFT':
    case 'LANDSCAPE-RIGHT': {
      if (window.width === window.height) {
        return orientation;
      }
      const windowIsPortrait = window.height > window.width;
      return isPortraitValue(orientation) === windowIsPortrait
        ? orientation
        : 'UNKNOWN';
    }
    default:
      return 'UNKNOWN';
  }
};

export const getCurrentScreenOrientation = (): Promise<ScreenOrientation> =>
  new Promise(resolve => {
    Orientation.getOrientation(orientation => {
      resolve(normalizeScreenOrientation(orientation));
    });
  });

export const applyScreenOrientation = (
  orientation: ScreenOrientation | null | undefined,
) => {
  switch (orientation) {
    case 'PORTRAIT':
      Orientation.lockToPortrait();
      break;
    case 'PORTRAIT-UPSIDEDOWN':
      Orientation.lockToPortraitUpsideDown();
      break;
    case 'LANDSCAPE-LEFT':
      Orientation.lockToLandscapeLeft();
      break;
    case 'LANDSCAPE-RIGHT':
      Orientation.lockToLandscapeRight();
      break;
    default:
      Orientation.unlockAllOrientations();
      break;
  }
};

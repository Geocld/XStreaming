import {Dimensions, NativeModules} from 'react-native';
import Orientation from 'react-native-orientation-locker';

const FullScreenManager = NativeModules.FullScreenManager;

/**
 * Report that no stream is active. This deliberately does NOT reset the
 * direction: the native side owns one process-wide orientation state, so a
 * rotation frozen with the system auto-rotate switch OFF (including a
 * 180-degree reversed one) survives leaving a stream, re-entering one,
 * dialogs and page focus changes.
 *
 * With auto-rotate ON the native side hands rotation back to the system
 * (SCREEN_ORIENTATION_USER); with it OFF the current direction is kept.
 *
 * orientation-locker's unlockAllOrientations() is only a fallback for builds
 * without the native module - it applies SCREEN_ORIENTATION_SENSOR, which
 * ignores the system switch.
 */
export const releaseStreamOrientation = () => {
  if (FullScreenManager?.setStreamOrientation) {
    FullScreenManager.setStreamOrientation('release');
    return;
  }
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

/**
 * Entering / resuming a stream: only report which axis is needed. Whether
 * 180-degree flips inside that axis are allowed is decided solely by the
 * system "Auto-rotate screen" switch, read by FullScreenManager - there is no
 * application-side toggle and no JS device-orientation listener hard-locking
 * the activity (that path ignored the system switch entirely).
 */
export const applyStreamOrientation = (portraitMode: boolean) => {
  if (FullScreenManager?.setStreamOrientation) {
    FullScreenManager.setStreamOrientation(
      portraitMode ? 'portrait' : 'landscape',
    );
    return;
  }
  if (portraitMode) {
    Orientation.lockToPortrait();
  } else {
    Orientation.lockToLandscape();
  }
};

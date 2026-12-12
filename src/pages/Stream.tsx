import {streamDimensions} from '../common/streamDimensions';
import React from 'react';
import {
  View,
  Text,
  Alert,
  NativeModules,
  Vibration,
  NativeEventEmitter,
  StyleSheet,
  ScrollView,
  Dimensions,
  ToastAndroid,
  Platform,
  AppState,
} from 'react-native';
import {
  Portal,
  Modal,
  Card,
  List,
  Button,
  IconButton,
  TextInput,
} from 'react-native-paper';
import { WebView } from 'react-native-webview';
import Orientation from 'react-native-orientation-locker';
import RNRestart from 'react-native-restart';
import Spinner from '../components/Spinner';
import XcloudApi from '../xCloud';
import { useSelector } from 'react-redux';
import { getSettings, saveSettings } from '../store/settingStore';
import { saveSettings as saveGamepadLayout } from '../store/gamepadStore';
import { getServerData } from '../store/serverStore';
import { useTranslation } from 'react-i18next';
import { debugFactory } from '../utils/debug';
import { GAMEPAD_MAPING } from '../common';
import WebApi from '../web';
import { XBOX_360_GAMEPAD_MAPING } from '../common/usbGamepadMaping';
import VirtualGamepad from '../components/VirtualGamepad';
import CustomVirtualGamepad from '../components/CustomVirtualGamepad';
import VirtualGamepadEditor, {
  ButtonConfig,
} from '../components/VirtualGamepadEditor';
import PerfPanel from '../components/PerfPanel';
import Display from '../components/Display';
import FSRDisplay from '../components/FSRDisplay';
import Audio from '../components/Audio';
import {
  normalizeMacroLoopIntervalMs,
  normalizeMacroSteps,
  VIRTUAL_MACRO_ALLOWED_BUTTONS,
  VIRTUAL_MACRO_BUTTON_NAME,
  DEFAULT_VIRTUAL_MACRO_SHORT_STEPS,
} from '../utils/virtualMacro';
import sessionStatsTracker, { formatDuration } from '../utils/sessionStatsTracker';
import {
  getCloudSessionTimeLimitSeconds,
  getActiveStreamStartTime,
  saveActiveStreamStartTime,
  clearActiveStreamStartTime,
  commitCloudPlaytimeDelta,
  formatRemainingPlaytimeShort,
  isFreeWithAdsTitle,
  resolveEffectiveAccountTier,
  getServerCloudPlaytimeSnapshot,
} from '../utils/xcloud';
import {
  suspendGamepadNavigation,
  resumeGamepadNavigation,
} from '../utils/useGamepadNavigation';

const log = debugFactory('StreamScreen');

const CONNECTED = 'connected';
const DUALSENSE = 'DualSenseController';
const LIVE_GAMEPAD_PROFILE = 'LiveLayout';
const PICTURE_IN_PICTURE_MODE_CHANGED = 'pictureInPictureModeChanged';

const {
  FullScreenManager,
  GamepadManager,
  SdlGamepadManager,
  UsbRumbleManager,
  SensorModule,
  GamepadSensorModule,
  PipManager,
} = NativeModules;

let defaultMaping: any = GAMEPAD_MAPING;
let triggerMax = 0.8;

const gpState = {
  A: 0,
  B: 0,
  X: 0,
  Y: 0,
  LeftShoulder: 0,
  RightShoulder: 0,
  LeftTrigger: 0,
  RightTrigger: 0,
  View: 0,
  Menu: 0,
  LeftThumb: 0,
  RightThumb: 0,
  DPadUp: 0,
  DPadDown: 0,
  DPadLeft: 0,
  DPadRight: 0,
  Nexus: 0,

  LeftThumbXAxis: 0.0,
  LeftThumbYAxis: 0.0,
  RightThumbXAxis: 0.0,
  RightThumbYAxis: 0.0,
};

function StreamScreen({ navigation, route }: any) {
  if (route?.params?.params) {
    route = {
      ...route,
      params: {
        ...route.params.params,
        ...route.params,
      },
    };
  }
  const { t } = useTranslation();
  const authentication = useSelector((state: any) => state.authentication);
  const streamingTokens = useSelector((state: any) => state.streamingTokens);
  const webToken = useSelector((state: any) => state.webToken);

  const [xHomeApi, setXHomeApi] = React.useState<any>(null);
  const [xCloudApi, setXCloudApi] = React.useState<any>(null);
  const streamApi =
    route.params?.streamType === 'cloud' ? xCloudApi : xHomeApi;
  const [settings, setSettings] = React.useState<any>({});
  const [isExiting, setIsExiting] = React.useState(false);
  const [showModal, setShowModal] = React.useState(false);
  const [showDisplayModal, setShowDisplayModal] = React.useState(false);
  const [showFSRDisplayModal, setShowFSRDisplayModal] = React.useState(false);
  const [showAudioModal, setShowAudioModal] = React.useState(false);
  const [showMessageModal, setShowMessageModal] = React.useState(false);
  const [showVirtualGamepad, setShowVirtualGamepad] = React.useState(false);
  const [connectState, setConnectState] = React.useState('');
  const [loading, setLoading] = React.useState(false);
  const [loadingText, setLoadingText] = React.useState('');
  const [performance, setPerformance] = React.useState<any>({});
  const [showPerformance, setShowPerformance] = React.useState(false);
  const [needPoweroff, setNeedPoweroff] = React.useState(false);
  const [modalMaxHeight, setModalMaxHeight] = React.useState(250);
  const [message, setMessage] = React.useState('');
  const [messageSending, setMessageSending] = React.useState(false);
  const [volume, setVolume] = React.useState(1);
  const [showGamepadEditor, setShowGamepadEditor] = React.useState(false);
  const [isRumbling, setIsRumbling] = React.useState(false);
  const isRumblingRef = React.useRef(false);
  const lastRumbleTime = React.useRef(0);
  const lastRumbleValues = React.useRef({ weak: 0, strong: 0, lt: 0, rt: 0 });
  const [editorProfile, setEditorProfile] = React.useState('');
  const [gamepadLayoutVersion, setGamepadLayoutVersion] = React.useState(0);
  const [openMicro, setOpenMicro] = React.useState(false);
  const [isInPictureInPicture, setIsInPictureInPicture] = React.useState(false);
  const isInPictureInPictureRef = React.useRef(false);
  const xHomeApiRef = React.useRef<any>(undefined);
  const xCloudApiRef = React.useRef<any>(undefined);

  const gpDownEventListener = React.useRef<any>(undefined);
  const gpUpEventListener = React.useRef<any>(undefined);
  const dpDownEventListener = React.useRef<any>(undefined);
  const dpUpEventListener = React.useRef<any>(undefined);
  const stickEventListener = React.useRef<any>(undefined);
  const triggerEventListener = React.useRef<any>(undefined);
  const timer = React.useRef<any>(undefined);
  const isRightstickMoving = React.useRef(false);
  const physicalRightStick = React.useRef({ x: 0, y: 0 });
  const gyroStick = React.useRef({ x: 0, y: 0 });
  const isTriggerWork = React.useRef(false);

  const usbGpEventListener = React.useRef<any>(undefined);
  const sensorEventListener = React.useRef<any>(undefined);
  const appStateSubscription = React.useRef<any>(undefined);
  const pipEventListener = React.useRef<any>(undefined);
  const isConnected = React.useRef(false);
  const macroSequenceTimersRef = React.useRef<any[]>([]);
  const activeMacroButtonsRef = React.useRef<Set<string>>(new Set());
  const activeMacroSticksRef = React.useRef<Set<string>>(new Set());
  const isMacroLoopRunningRef = React.useRef(false);
  const webviewRef = React.useRef(null);
  const initialSessionStartTime = React.useMemo(() => {
    return getActiveStreamStartTime(
      route.params?.streamType,
      route.params?.sessionId,
    );
  }, [route.params?.sessionId, route.params?.streamType]);

  const isFreeTierWithAds = React.useMemo(() => {
    if (route.params?.streamType !== 'cloud') {
      return false;
    }
    const resolvedTier = resolveEffectiveAccountTier(
      route.params?.accountTier,
    );
    if (resolvedTier === 'Free') {
      return true;
    }
    const rawTier = String(route.params?.accountTier || '').toLowerCase();
    if (rawTier === 'free' || rawTier === 'essential') {
      return true;
    }
    const snapshot = getServerCloudPlaytimeSnapshot();
    if (
      snapshot?.status === 'ad_supported' ||
      snapshot?.status === 'exhausted'
    ) {
      return true;
    }
    return false;
  }, [
    route.params?.accountTier,
    route.params?.streamType,
  ]);

  const sessionStartTimeRef = React.useRef(
    isFreeTierWithAds ? 0 : initialSessionStartTime,
  );
  const sessionLimitSecondsRef = React.useRef(0);
  const lastCloudMeterCommitRef = React.useRef(0);

  const isAdPlayingRef = React.useRef(isFreeTierWithAds);
  const [isAdPlaying, setIsAdPlaying] = React.useState(isFreeTierWithAds);
  const adSafetyTimerRef = React.useRef<any>(null);

  const startSessionPlaytimeTracking = React.useCallback(
    (serverLimitSeconds?: number) => {
      if (adSafetyTimerRef.current) {
        clearTimeout(adSafetyTimerRef.current);
        adSafetyTimerRef.current = null;
      }
      isAdPlayingRef.current = false;
      setIsAdPlaying(false);

      if (!sessionStartTimeRef.current) {
        sessionStartTimeRef.current = Date.now();
      }

      if (route.params?.streamType === 'cloud') {
        if (!lastCloudMeterCommitRef.current) {
          lastCloudMeterCommitRef.current = Date.now();
        }
        const serverLimit =
          serverLimitSeconds ||
          streamApi?.getSessionLimitInSeconds?.() ||
          xCloudApiRef.current?.getSessionLimitInSeconds?.() ||
          0;
        const currentElapsed =
          sessionStartTimeRef.current > 0
            ? Math.max(
              0,
              Math.floor((Date.now() - sessionStartTimeRef.current) / 1000),
            )
            : 0;
        const limit = getCloudSessionTimeLimitSeconds({
          streamType: route.params?.streamType,
          accountTier: route.params?.accountTier,
          titleItem: route.params?.titleItem,
          serverLimitSeconds: serverLimit,
          elapsedSeconds: currentElapsed,
        });
        if (limit > 0) {
          sessionLimitSecondsRef.current = limit;
          saveActiveStreamStartTime(
            route.params?.streamType,
            route.params?.sessionId,
            sessionStartTimeRef.current,
            limit,
          );
        }
      }
    },
    [
      route.params?.accountTier,
      route.params?.sessionId,
      route.params?.streamType,
      route.params?.titleItem,
      streamApi,
    ],
  );

  const flushCloudPlaytime = React.useCallback(
    (force = false) => {
      if (
        route.params?.streamType !== 'cloud' ||
        isAdPlayingRef.current ||
        lastCloudMeterCommitRef.current <= 0
      ) {
        return;
      }
      const now = Date.now();
      const deltaSeconds = Math.floor(
        (now - lastCloudMeterCommitRef.current) / 1000,
      );
      if ((force && deltaSeconds >= 1) || deltaSeconds >= 30) {
        lastCloudMeterCommitRef.current += deltaSeconds * 1000;
        commitCloudPlaytimeDelta({
          streamType: route.params?.streamType,
          tier: route.params?.accountTier,
          deltaSeconds,
        });
      }
    },
    [route.params?.accountTier, route.params?.streamType],
  );

  const ensureSessionStartTime = React.useCallback(() => {
    if (isAdPlayingRef.current) {
      return 0;
    }
    if (!sessionStartTimeRef.current) {
      const active = getActiveStreamStartTime(
        route.params?.streamType,
        route.params?.sessionId,
      );
      sessionStartTimeRef.current = active > 0 ? active : Date.now();
      saveActiveStreamStartTime(
        route.params?.streamType,
        route.params?.sessionId,
        sessionStartTimeRef.current,
        sessionLimitSecondsRef.current,
      );
    }
    return sessionStartTimeRef.current;
  }, [route.params?.sessionId, route.params?.streamType]);
  const hasReminded60MinRef = React.useRef(false);
  const hasReminded15MinRef = React.useRef(false);
  const hasReminded5MinRef = React.useRef(false);
  const playtimeReminderTimerRef = React.useRef<any>(null);
  const [playtimeReminder, setPlaytimeReminder] = React.useState<{
    visible: boolean;
    minutes: number;
  }>({ visible: false, minutes: 0 });

  const triggerPlaytimeReminder = React.useCallback(
    (minutes: number) => {
      setPlaytimeReminder({
        visible: true,
        minutes,
      });
      try {
        Vibration.vibrate([0, 250, 150, 250]);
      } catch { }
      try {
        GamepadManager.vibrate(
          400,
          0.5,
          0.5,
          0.2,
          0.2,
          settings?.rumble_intensity || 3,
        );
      } catch { }
      if (playtimeReminderTimerRef.current) {
        clearTimeout(playtimeReminderTimerRef.current);
      }
      playtimeReminderTimerRef.current = setTimeout(() => {
        setPlaytimeReminder(prev => ({ ...prev, visible: false }));
      }, 8500);
    },
    [settings?.rumble_intensity],
  );

  const sessionLimitSeconds = React.useMemo(() => {
    const initialElapsed =
      initialSessionStartTime > 0
        ? Math.max(0, Math.floor((Date.now() - initialSessionStartTime) / 1000))
        : 0;
    return getCloudSessionTimeLimitSeconds({
      streamType: route.params?.streamType,
      accountTier: route.params?.accountTier,
      titleItem: route.params?.titleItem,
      serverLimitSeconds: xCloudApiRef.current?.getSessionLimitInSeconds?.(),
      elapsedSeconds: initialElapsed,
    });
  }, [
    initialSessionStartTime,
    route.params?.streamType,
    route.params?.accountTier,
    route.params?.titleItem,
  ]);

  React.useEffect(() => {
    sessionLimitSecondsRef.current = sessionLimitSeconds;
  }, [sessionLimitSeconds]);

  React.useEffect(() => {
    let interval: any = null;
    if (connectState === CONNECTED) {
      if (!isAdPlayingRef.current) {
        startSessionPlaytimeTracking();
      } else {
        log.info(
          'Connected on Free tier with ads. Waiting for ads to finish before counting playtime...',
        );
        if (adSafetyTimerRef.current) {
          clearTimeout(adSafetyTimerRef.current);
        }
        adSafetyTimerRef.current = setTimeout(() => {
          if (isAdPlayingRef.current) {
            log.info(
              'Ad safety timeout reached (60s). Starting playtime tracking fallback.',
            );
            startSessionPlaytimeTracking();
          }
        }, 60 * 1000);
      }
      interval = setInterval(() => {
        const now = Date.now();
        if (isAdPlayingRef.current) {
          setPerformance(prev => {
            const playtimeFormatted = t('Ad in progress');
            if (!prev) {
              return { playtimeFormatted };
            }
            return { ...prev, playtimeFormatted };
          });
        } else if (sessionStartTimeRef.current > 0) {
          flushCloudPlaytime(false);
          const elapsed = Math.max(
            0,
            Math.floor((now - sessionStartTimeRef.current) / 1000),
          );
          const limit = sessionLimitSecondsRef.current;
          const playtimeStr = formatDuration(elapsed);
          let playtimeFormatted = playtimeStr;
          if (limit > 3600) {
            const remaining = Math.max(0, limit - elapsed);
            playtimeFormatted = `${playtimeStr} · ${formatRemainingPlaytimeShort(
              remaining,
            )}`;
          } else if (limit > 0) {
            playtimeFormatted = `${playtimeStr} / ${formatDuration(limit)}`;
          }

          setPerformance(prev => {
            if (!prev) {
              return { playtimeFormatted };
            }
            return { ...prev, playtimeFormatted };
          });

          if (limit > 0 && elapsed >= 30) {
            const remaining = limit - elapsed;
            if (
              remaining <= 5 * 60 &&
              remaining > 0 &&
              !hasReminded5MinRef.current
            ) {
              hasReminded5MinRef.current = true;
              hasReminded15MinRef.current = true;
              hasReminded60MinRef.current = true;
              triggerPlaytimeReminder(5);
            } else if (
              remaining <= 15 * 60 &&
              remaining > 0 &&
              !hasReminded15MinRef.current
            ) {
              hasReminded15MinRef.current = true;
              hasReminded60MinRef.current = true;
              triggerPlaytimeReminder(15);
            } else if (
              limit > 60 * 60 &&
              remaining <= 60 * 60 &&
              remaining > 0 &&
              !hasReminded60MinRef.current
            ) {
              hasReminded60MinRef.current = true;
              triggerPlaytimeReminder(60);
            }
          }
        }
      }, 1000);
    }

    return () => {
      flushCloudPlaytime(true);
      if (interval) {
        clearInterval(interval);
      }
      if (adSafetyTimerRef.current) {
        clearTimeout(adSafetyTimerRef.current);
        adSafetyTimerRef.current = null;
      }
    };
  }, [
    connectState,
    flushCloudPlaytime,
    startSessionPlaytimeTracking,
    t,
    triggerPlaytimeReminder,
  ]);

  React.useEffect(() => {
    let layoutTimer: any = null;
    const lockTimer = setTimeout(() => {
      Orientation.lockToLandscape();

      layoutTimer = setTimeout(() => {
        const { height: dHeight } = Dimensions.get('window');
        setModalMaxHeight(dHeight - 50);
      }, 100);
    }, 500);

    return () => {
      clearTimeout(lockTimer);
      if (layoutTimer) {
        clearTimeout(layoutTimer);
      }
      Orientation.unlockAllOrientations();
    };
  }, [route.params?.sessionId, route.params?.streamType]);

  React.useEffect(() => {
    GamepadManager.setCurrentScreen('stream');
    suspendGamepadNavigation();
    const isUsbMode = route.params?.isUsbMode || false;
    const usbController = route.params?.usbController || 'Xbox360Controller';

    const _settings = getSettings();
    const innerServer = getServerData();

    if (
      _settings.use_inner_turn_server &&
      innerServer &&
      innerServer.url &&
      innerServer.username &&
      innerServer.credential
    ) {
      _settings.server_url = innerServer.url;
      _settings.server_username = innerServer.username;
      _settings.server_credential = innerServer.credential;
    }
    setSettings(_settings);

    const sweap = obj => {
      return Object.fromEntries(
        Object.entries(obj).map(([key, value]) => [value, key]),
      );
    };

    if (isUsbMode) {
      defaultMaping = XBOX_360_GAMEPAD_MAPING;
      // console.log('defaultMaping:', defaultMaping);
    }
    let gpMaping = sweap(defaultMaping);
    if (!isUsbMode && _settings.native_gamepad_maping) {
      gpMaping = sweap(_settings.native_gamepad_maping);
    }
    const isSdlKernel = !isUsbMode && _settings.gamepad_kernal === 'SDL';
    const isNativeKernel =
      !isUsbMode &&
      (_settings.gamepad_kernal === 'Native' ||
        _settings.gamepad_kernal === 'SDL');

    const normaliseAxis = value => {
      if (_settings.dead_zone) {
        if (Math.abs(value) < _settings.dead_zone) {
          return 0;
        }

        value = value - Math.sign(value) * _settings.dead_zone;
        value /= 1.0 - _settings.dead_zone;

        // Joystick edge compensation
        const THRESHOLD = 0.8;
        const MAX_VALUE = 1;
        const compensation = _settings.edge_compensation / 100 || 0;
        if (Math.abs(value) > THRESHOLD) {
          if (value > 0) {
            value = Math.min(value + compensation, MAX_VALUE);
          } else {
            value = Math.max(value - compensation, -MAX_VALUE);
          }
        }
        return value;
      } else {
        return value;
      }
    };

    FullScreenManager.immersiveModeOn();

    const stopVibrate = () => {
      GamepadManager.vibrate(10, 0, 0, 0, 0, 3);
      setIsRumbling(false);
    };

    const resetButtonState = () => {
      const keys = [
        'A',
        'B',
        'X',
        'Y',
        'LeftShoulder',
        'RightShoulder',
        'View',
        'Menu',
        'LeftThumb',
        'RightThumb',
        'DPadUp',
        'DPadDown',
        'DPadLeft',
        'DPadRight',
        'Nexus',
      ];
      keys.forEach(k => {
        gpState[k] = 0;
      });
    };

    const getPressedButtons = combinedValue => {
      const pressedButtons: any = [];
      for (const [button, value] of Object.entries(XBOX_360_GAMEPAD_MAPING)) {
        // eslint-disable-next-line no-bitwise
        if ((combinedValue & value) === value) {
          pressedButtons.push(button);
        }
      }
      return pressedButtons;
    };

    const setGpState = combinedKeys => {
      const keys = [
        'A',
        'B',
        'X',
        'Y',
        'LeftShoulder',
        'RightShoulder',
        'View',
        'Menu',
        'LeftThumb',
        'RightThumb',
        'DPadUp',
        'DPadDown',
        'DPadLeft',
        'DPadRight',
        'Nexus',
      ];
      keys.forEach(k => {
        if (combinedKeys.includes(k)) {
          gpState[k] = 1;
        } else {
          gpState[k] = 0;
        }
      });
    };

    const eventEmitter = new NativeEventEmitter();
    PipManager?.setAutoPipEnabled?.(false);
    appStateSubscription.current && appStateSubscription.current.remove();
    appStateSubscription.current = AppState.addEventListener(
      'change',
      async state => {
        if (
          !Platform.isTV &&
          state === 'background' &&
          isConnected.current &&
          _settings.picture_in_picture &&
          !isInPictureInPictureRef.current
        ) {
          try {
            const enteredPip = await PipManager?.enterPipMode?.();
            if (enteredPip) {
              return;
            }
          } catch (error) { }
        }
      },
    );

    pipEventListener.current = eventEmitter.addListener(
      PICTURE_IN_PICTURE_MODE_CHANGED,
      event => {
        const nextIsInPip = !!event?.isInPictureInPictureMode;
        isInPictureInPictureRef.current = nextIsInPip;
        setIsInPictureInPicture(nextIsInPip);
        if (nextIsInPip) {
          postData2Webview('hidePerformance', {});
          setShowModal(false);
          setShowDisplayModal(false);
          setShowFSRDisplayModal(false);
          setShowAudioModal(false);
          setShowMessageModal(false);
          setShowGamepadEditor(false);
          macroSequenceTimersRef.current.forEach(timeoutId =>
            clearTimeout(timeoutId),
          );
          macroSequenceTimersRef.current = [];
        } else {
          Orientation.lockToLandscape();
          if (
            _settings.show_performance &&
            _settings.gamepad_kernal === 'Web'
          ) {
            postData2Webview('showPerformance', {});
          }
        }
      },
    );

    // USB Mode
    if (isUsbMode) {
      log.info('Entry usb mode');
      log.info('Usb controller: ' + usbController);
      if (usbController === DUALSENSE) {
        UsbRumbleManager.setDsController(
          16,
          124,
          16,
          0,
          0,
          0,
          0,
          0,
          _settings.left_trigger_type || 0,
          _settings.left_trigger_effects || [],
          _settings.right_trigger_type || 0,
          _settings.right_trigger_effects || [],
        );
      }
      usbGpEventListener.current = eventEmitter.addListener(
        'onGamepadReport',
        params => {
          const {
            keyCode,
            leftTrigger,
            rightTrigger,
            leftStickX,
            leftStickY,
            rightStickX,
            rightStickY,
          } = params;

          // console.log('gpMaping:', gpMaping);
          // console.log('usb keyCode:', keyCode);
          // Button
          if (keyCode !== 0) {
            const keys = getPressedButtons(keyCode);
            setGpState(keys);
          } else {
            resetButtonState();
          }

          // Trigger
          gpState.LeftTrigger = leftTrigger;
          gpState.RightTrigger = rightTrigger;

          // Joystick
          gpState.LeftThumbXAxis = normaliseAxis(leftStickX);
          gpState.LeftThumbYAxis = normaliseAxis(leftStickY);
          gpState.RightThumbXAxis = normaliseAxis(rightStickX);
          gpState.RightThumbYAxis = normaliseAxis(rightStickY);
        },
      );

      timer.current = setInterval(() => {
        postData2Webview('gamepad', gpState);
      }, 1000 / _settings.polling_rate);
    } else if (isNativeKernel) {
      log.info(isSdlKernel ? 'Entry SDL gamepad mode' : 'Entry native mode');
      if (isSdlKernel) {
        Promise.resolve(
          SdlGamepadManager?.startController?.(
            _settings.dead_zone ?? 0,
            _settings.edge_compensation ?? 0,
            !!_settings.short_trigger,
            false,
          ),
        ).catch(() => { });
      }
      gpDownEventListener.current = eventEmitter.addListener(
        'onGamepadKeyDown',
        event => {
          // console.log('onGamepadKeyDown:', event);
          const keyCode = event.keyCode;
          const keyName = gpMaping[keyCode];
          if (!keyName) {
            return;
          }

          if (keyName === 'LeftTrigger' || keyName === 'RightTrigger') {
            if (_settings.short_trigger) {
              gpState[keyName] = 1;
            }
          } else {
            gpState[keyName] = 1;
          }
          postData2Webview('gamepad', gpState);
        },
      );

      gpUpEventListener.current = eventEmitter.addListener(
        'onGamepadKeyUp',
        event => {
          const keyCode = event.keyCode;
          const keyName = gpMaping[keyCode];
          if (!keyName) {
            return;
          }

          if (keyName === 'LeftTrigger' || keyName === 'RightTrigger') {
            if (_settings.short_trigger) {
              gpState[keyName] = 0;
            }
          } else {
            gpState[keyName] = 0;
          }
          postData2Webview('gamepad', gpState);
        },
      );

      const syncDpadState = pressedKeys => {
        const activeKeys = new Set(pressedKeys ?? []);
        const _gpMaping = _settings.native_gamepad_maping ?? defaultMaping;
        ['DPadUp', 'DPadDown', 'DPadLeft', 'DPadRight'].forEach(direction => {
          const keyCode = _gpMaping[direction];
          const keyName = gpMaping[keyCode];
          if (!keyName) {
            return;
          }
          gpState[keyName] = activeKeys.has(keyCode) ? 1 : 0;
        });
      };

      dpDownEventListener.current = eventEmitter.addListener(
        'onDpadKeyDown',
        event => {
          const pressedKeys = Array.isArray(event.dpadIdxList)
            ? event.dpadIdxList
            : event.dpadIdx >= 0
              ? [event.dpadIdx]
              : [];
          syncDpadState(pressedKeys);
        },
      );

      dpUpEventListener.current = eventEmitter.addListener(
        'onDpadKeyUp',
        () => {
          syncDpadState([]);
        },
      );

      stickEventListener.current = eventEmitter.addListener(
        'onStickMove',
        event => {
          // console.log('onStickMove:', event);
          gpState.LeftThumbXAxis = normaliseAxis(event.leftStickX);
          gpState.LeftThumbYAxis = normaliseAxis(event.leftStickY);

          const normRx = normaliseAxis(event.rightStickX);
          const normRy = normaliseAxis(event.rightStickY);
          physicalRightStick.current = { x: normRx, y: normRy };

          if (Math.abs(normRx) > 0.05 || Math.abs(normRy) > 0.05) {
            isRightstickMoving.current = true;
          } else {
            isRightstickMoving.current = false;
          }

          gpState.RightThumbXAxis = Math.max(
            -1,
            Math.min(1, Number((normRx + gyroStick.current.x).toFixed(3))),
          );
          gpState.RightThumbYAxis = Math.max(
            -1,
            Math.min(1, Number((normRy + gyroStick.current.y).toFixed(3))),
          );
        },
      );

      triggerEventListener.current = eventEmitter.addListener(
        'onTrigger',
        event => {
          // console.log('onTrigger:', event);

          // Notice: some controllers will emit onTrigger and onGamepadKeyDown at the same time
          if (
            !isTriggerWork.current &&
            (event.leftTrigger > 0 || event.rightTrigger > 0)
          ) {
            isTriggerWork.current = true;
          }

          if (!isTriggerWork.current) {
            return;
          }

          // Short trigger
          if (_settings.short_trigger) {
            triggerMax = _settings.dead_zone;
            gpState.LeftTrigger = event.leftTrigger >= triggerMax ? 1 : 0;
          } else {
            // Line trigger
            gpState.LeftTrigger =
              event.leftTrigger >= 0.05 ? event.leftTrigger : 0;
          }

          // Short trigger
          if (_settings.short_trigger) {
            triggerMax = _settings.dead_zone;
            gpState.RightTrigger = event.rightTrigger >= triggerMax ? 1 : 0;
          } else {
            // Line trigger
            gpState.RightTrigger =
              event.rightTrigger >= 0.05 ? event.rightTrigger : 0;
          }
        },
      );

      timer.current = setInterval(() => {
        postData2Webview('gamepad', gpState);
      }, 1000 / _settings.polling_rate);
    }

    if (_settings.sensor) {
      const sensorManager =
        _settings.sensor === 2 ? GamepadSensorModule : SensorModule;

      sensorManager.startSensor(
        _settings.sensor_sensitivity_x,
        _settings.sensor_sensitivity_y,
      );

      sensorEventListener.current = eventEmitter.addListener(
        'SensorData',
        params => {
          const { x, y } = params;

          let stickX = x / 32767;
          let stickY = y / 32767;

          const scaleX =
            _settings.sensor_sensitivity_x > 10000
              ? _settings.sensor_sensitivity_x / 10000
              : 1;

          const scaleY =
            _settings.sensor_sensitivity_y > 10000
              ? _settings.sensor_sensitivity_y / 10000
              : 1;

          switch (_settings.sensor_invert) {
            case 1: // x
              stickX = -stickX;
              break;
            case 2: // y
              stickY = -stickY;
              break;
            case 3: // All
              stickX = -stickX;
              stickY = -stickY;
              break;
            case 4: // x <-> y
              const temp = stickX;
              stickX = stickY;
              stickY = temp;
              break;
            default:
              break;
          }

          let isGyroTriggerActive = false;
          if (_settings.sensor_type === 1) {
            isGyroTriggerActive = gpState.LeftTrigger >= _settings.dead_zone;
          } else if (_settings.sensor_type === 2) {
            isGyroTriggerActive = gpState.LeftShoulder > 0;
          } else if (_settings.sensor_type === 3) {
            isGyroTriggerActive =
              gpState.LeftTrigger >= _settings.dead_zone ||
              gpState.LeftShoulder > 0;
          } else if (_settings.sensor_type === 4) {
            isGyroTriggerActive = true;
          }

          if (isGyroTriggerActive) {
            gyroStick.current = {
              x: Number((stickX * scaleX).toFixed(3)),
              y: Number((stickY * scaleY).toFixed(3)),
            };
          } else {
            gyroStick.current = { x: 0, y: 0 };
          }

          const baseStickX = physicalRightStick.current.x;
          const baseStickY = physicalRightStick.current.y;

          gpState.RightThumbXAxis = Math.max(
            -1,
            Math.min(1, Number((baseStickX + gyroStick.current.x).toFixed(3))),
          );
          gpState.RightThumbYAxis = Math.max(
            -1,
            Math.min(1, Number((baseStickY + gyroStick.current.y).toFixed(3))),
          );
        },
      );
    }

    navigation.addListener('beforeRemove', e => {
      stopVibrate();
      if (Platform.isTV) {
        if (e.data.action.type !== 'GO_BACK') {
          navigation.dispatch(e.data.action);
        } else {
          // Exit directly in Android TV
          const _streamApi =
            route.params?.streamType === 'cloud'
              ? xCloudApiRef.current
              : xHomeApiRef.current;
          postData2Webview('disconnect', {});
          setIsExiting(true);
          if (_streamApi) {
            _streamApi.stopStream().then(() => {
              setTimeout(() => {
                setIsExiting(false);
                Orientation.unlockAllOrientations();
                FullScreenManager.immersiveModeOff();
                const currentSettings = getSettings();
                const isShowReport =
                  String(currentSettings.show_session_report) === 'true';
                const sessionReport = isShowReport
                  ? sessionStatsTracker.finishSession()
                  : undefined;
                const dest =
                  route.params?.streamType === 'cloud' ? 'Cloud' : 'Home';
                navigation.navigate({
                  name: dest,
                  params: { needRefresh: true, sessionReport },
                });
              }, 2000);
            });
          } else {
            Orientation.unlockAllOrientations();
            FullScreenManager.immersiveModeOff();
            const currentSettings = getSettings();
            const isShowReport =
              String(currentSettings.show_session_report) === 'true';
            const sessionReport = isShowReport
              ? sessionStatsTracker.finishSession()
              : undefined;
            const dest =
              route.params?.streamType === 'cloud' ? 'Cloud' : 'Home';
            navigation.navigate({
              name: dest,
              params: { needRefresh: true, sessionReport },
            });
          }
        }
      } else {
        if (e.data.action.type !== 'GO_BACK') {
          navigation.dispatch(e.data.action);
        } else {
          e.preventDefault();

          // Show confirm modal
          setShowModal(true);
          GamepadManager.setCurrentScreen('');
          resumeGamepadNavigation();
        }
      }
    });
    if (route.params?.sessionId) {
      log.info('Stream screen receive sessionId:', route.params?.sessionId);
    }
    if (route.params?.streamType) {
      log.info('Stream screen receive streamType:', route.params?.streamType);
    }
    if (streamingTokens.xHomeToken) {
      const _xHomeApi = new XcloudApi(
        streamingTokens.xHomeToken.getDefaultRegion().baseUri,
        streamingTokens.xHomeToken.data.gsToken,
        'home',
        authentication,
      );
      setXHomeApi(_xHomeApi);
      xHomeApiRef.current = _xHomeApi;
    }
    if (streamingTokens.xCloudToken) {
      const _xCloudApi = new XcloudApi(
        streamingTokens.xCloudToken.getDefaultRegion().baseUri,
        streamingTokens.xCloudToken.data.gsToken,
        'cloud',
        authentication,
      );
      setXCloudApi(_xCloudApi);
      xCloudApiRef.current = _xCloudApi;
    }

    const kernelReadyTimer = setTimeout(() => {
      if (_settings.gamepad_kernal === 'Web') {
        // @ts-ignore
        webviewRef.current && webviewRef.current.requestFocus();
      }
      if (isNativeKernel) {
        // setFocusable(false);
        // @ts-ignore
        webviewRef.current && webviewRef.current.stopLoading();
      }
    }, 500);

    return () => {
      clearTimeout(kernelReadyTimer);
      macroSequenceTimersRef.current.forEach(timeoutId =>
        clearTimeout(timeoutId),
      );
      macroSequenceTimersRef.current = [];
      FullScreenManager.immersiveModeOff();
      stopVibrate();
      usbGpEventListener.current && usbGpEventListener.current.remove();
      gpDownEventListener.current && gpDownEventListener.current.remove();
      gpUpEventListener.current && gpUpEventListener.current.remove();
      dpDownEventListener.current && dpDownEventListener.current.remove();
      dpUpEventListener.current && dpUpEventListener.current.remove();
      stickEventListener.current && stickEventListener.current.remove();
      triggerEventListener.current && triggerEventListener.current.remove();
      sensorEventListener.current && sensorEventListener.current.remove();
      appStateSubscription.current && appStateSubscription.current.remove();
      pipEventListener.current && pipEventListener.current.remove();
      timer.current && clearInterval(timer.current);
      PipManager?.setAutoPipEnabled?.(false);
      GamepadManager.setCurrentScreen('');
      resumeGamepadNavigation();
      SdlGamepadManager?.stopController?.();
      SensorModule.stopSensor();
      GamepadSensorModule.stopSensor();
    };
  }, [
    route.params?.sessionId,
    route.params?.streamType,
    route.params?.isUsbMode,
    route.params?.usbController,
    streamingTokens,
    navigation,
    authentication,
  ]);

  const uri = 'file:///android_asset/stream/index.html';

  const handlePowerOff = async () => {
    const webApi = new WebApi(webToken);
    const powerOffRes = await webApi.powerOff(route.params?.sessionId);
    console.log('powerOff:', powerOffRes);
  };

  const handleSendMessage = async () => {
    const webApi = new WebApi(webToken);
    setMessageSending(true);
    let text = message.trim();
    if (message.length > 100) {
      text = text.substring(0, 100);
    }
    try {
      await webApi.sendText(route.params?.sessionId, text);
      setMessage('');
      ToastAndroid.show(t('Sended'), ToastAndroid.SHORT);
    } catch (e) { }
    setMessageSending(false);
  };

  const handleExit = () => {
    if (isExiting) {
      return;
    }
    if (adSafetyTimerRef.current) {
      clearTimeout(adSafetyTimerRef.current);
      adSafetyTimerRef.current = null;
    }
    flushCloudPlaytime(true);
    lastCloudMeterCommitRef.current = 0;
    if (playtimeReminderTimerRef.current) {
      clearTimeout(playtimeReminderTimerRef.current);
    }
    setIsExiting(true);
    Orientation.unlockAllOrientations();
    clearActiveStreamStartTime(route.params?.sessionId);
    streamApi.stopStream().then(() => {
      if (needPoweroff) {
        handlePowerOff();
      }
      setTimeout(() => {
        setIsExiting(false);
        FullScreenManager.immersiveModeOff();
        const currentSettings = getSettings();
        const isShowReport =
          String(currentSettings.show_session_report) === 'true';
        const sessionReport = isShowReport
          ? sessionStatsTracker.finishSession()
          : undefined;
        const dest = route.params?.streamType === 'cloud' ? 'Cloud' : 'Home';
        navigation.navigate({
          name: dest,
          params: { needRefresh: true, sessionReport },
        });
      }, 500);
    });
  };

  const handleTimeoutExit = () => {
    streamApi.stopStream().then(() => {
      authentication._tokenStore &&
        authentication._tokenStore.clearTokenUpdateTime();
      setTimeout(() => {
        RNRestart.restart();
      }, 100);
    });
  };

  const handleCloseModal = () => {
    setShowModal(false);
    GamepadManager.setCurrentScreen('stream');
    suspendGamepadNavigation();
    if (settings.gamepad_kernal === 'Web') {
      // @ts-ignore
      webviewRef.current && webviewRef.current.requestFocus();
    }
  };

  const postData2Webview = (type, value) => {
    webviewRef.current &&
      // @ts-ignore
      webviewRef.current.postMessage(JSON.stringify({ type, value }));
  };

  const handleWebviewMessage = event => {
    const data = JSON.parse(event.nativeEvent.data);
    const { type, message } = data;
    if (type === 'other') {
      Alert.alert(message);
    }
    if (type === 'xcloudReady') {
      const _settings = getSettings();
      log.info('Get localSettings:', _settings);

      setLoading(true);
      setLoadingText(t('Connecting...'));

      const handleQueueProgress = (info: any) => {
        if (info.state === 'WaitingForResources') {
          if (
            typeof info.estimatedWaitInSeconds === 'number' &&
            info.estimatedWaitInSeconds > 0
          ) {
            if (info.estimatedWaitInSeconds > 60) {
              const minutes = Math.ceil(info.estimatedWaitInSeconds / 60);
              let msg = t('In queue: ~{{min}} min wait', { min: minutes });
              if (info.position) {
                msg +=
                  '\n' + t('Position in queue: {{pos}}', { pos: info.position });
              }
              setLoadingText(msg);
            } else {
              let msg = t('In queue: less than a minute...');
              if (info.position) {
                msg +=
                  '\n' + t('Position in queue: {{pos}}', { pos: info.position });
              }
              setLoadingText(msg);
            }
          } else {
            let msg = t('In queue, waiting for available server...');
            if (info.position) {
              msg +=
                '\n' + t('Position in queue: {{pos}}', { pos: info.position });
            }
            setLoadingText(msg);
          }
        } else if (info.state === 'Provisioning') {
          setLoadingText(t('Allocating cloud server...'));
        } else if (info.state === 'ReadyToConnect') {
          setLoadingText(t('Ready to connect, authenticating...'));
        }
      };

      streamApi
        .startSession(
          route.params?.sessionId,
          _settings.resolution,
          handleQueueProgress,
        )
        .then(configuration => {
          setLoading(false);
          postData2Webview('startSessionEnd', configuration);
        })
        .catch(e => {
          setLoading(false);
          if (e !== '') {
            let msg = '';
            if (typeof e === 'string') {
              if (e.includes('WaitingForServerToRegister')) {
                if (e.includes('disabled streaming')) {
                  msg = '[StartSession] Fail:' + t('DisabledStreamingErr') + e;
                } else {
                  msg =
                    '[StartSession] Fail:' +
                    t('WaitingForServerToRegister') +
                    e;
                }
              } else if (e.includes('xboxstreaminghelper.cpp')) {
                msg = '[StartSession] Fail:' + t('XboxstreaminghelperErr') + e;
              } else {
                msg = '[StartSession] Fail:' + e;
              }
            } else {
              if (e.message?.indexOf('400') > -1) {
                const error =
                  route.params?.streamType === 'cloud'
                    ? t('noAllow')
                    : t('homeNoAllow');
                msg =
                  `[StartSession](${route.params?.streamType === 'cloud' ? 'Cloud' : 'Home'
                  }) - (${route.params?.sessionId}) Fail:` + error;
              } else {
                msg =
                  `[StartSession](${route.params?.streamType === 'cloud' ? 'Cloud' : 'Home'
                  }) - (${route.params?.sessionId}) Fail:` + e;
              }
            }
            Alert.alert(t('Warning'), msg, [
              {
                text: t('Confirm'),
                style: 'default',
                onPress: () => {
                  if (isExiting) {
                    return;
                  }
                  Orientation.unlockAllOrientations();
                  const dest =
                    route.params?.streamType === 'cloud' ? 'Cloud' : 'Home';
                  navigation.navigate(dest);
                },
              },
            ]);
          }
        });
    }
    if (type === 'xcloudOfferReady') {
      // log.info('receive client offer:', message);
      // sendSdp
      streamApi
        .sendSDPOffer(message)
        .then(sdpResponse => {
          log.info('sdpResponse.exchangeResponse:', sdpResponse);
          const sdpDetails = JSON.parse(sdpResponse.exchangeResponse);
          postData2Webview('sendSDPOfferEnd', sdpDetails);
        })
        .catch(e => {
          Alert.alert(t('Warning'), '[sendSDPOffer] fail:' + e, [
            {
              text: t('Confirm'),
              style: 'default',
              onPress: () => {
                handleExit();
              },
            },
          ]);
        });
    }
    if (type === 'sendICEReady') {
      log.info('sendICEReady');
      // SendICE
      streamApi
        .sendICECandidates(message)
        .then(candidates => {
          log.info('Client - ICE Candidates:', JSON.stringify(candidates));
          postData2Webview('sendIceEnd', candidates);
        })
        .catch(e => {
          Alert.alert(t('Warning'), '[sendICECandidates] fail:' + e, [
            {
              text: t('Confirm'),
              style: 'default',
              onPress: () => {
                handleExit();
              },
            },
          ]);
        });
    }
    if (type === 'sendKeepalive') {
      log.info('sendKeepalive');
      streamApi
        .sendKeepalive()
        .then(result => {
          log.info('StartStream keepalive:', JSON.stringify(result));
          if (result?.reason === 'KickForOutOfStreamingTime') {
            Alert.alert(
              t('Session ended'),
              t(
                'Your cloud gaming session has ended because your playtime limit was reached.',
              ),
              [
                {
                  text: t('Confirm'),
                  style: 'default',
                  onPress: () => {
                    handleExit();
                  },
                },
              ],
              { cancelable: false },
            );
          }
        })
        .catch(error => {
          log.error(
            'Failed to send keepalive. Error details:\n',
            JSON.stringify(error),
          );
        });
    }
    if (type === 'streamingClosed') {
      const elapsed =
        sessionStartTimeRef.current > 0
          ? Math.floor((Date.now() - sessionStartTimeRef.current) / 1000)
          : 0;
      const isOutOfPlaytime =
        route.params?.streamType === 'cloud' &&
        !isAdPlayingRef.current &&
        sessionLimitSecondsRef.current > 0 &&
        elapsed >= sessionLimitSecondsRef.current - 15;
      Alert.alert(
        isOutOfPlaytime ? t('Session ended') : t('Warning'),
        isOutOfPlaytime
          ? t(
              'Your cloud gaming session has ended because your playtime limit was reached.',
            )
          : t('Streaming is closed'),
        [
          {
            text: t('Confirm'),
            style: 'default',
            onPress: () => {
              handleExit();
            },
          },
        ],
        { cancelable: false },
      );
    }
    if (type === 'deviceVibration') {
      if (isAdPlayingRef.current) {
        startSessionPlaytimeTracking();
      }
      const { rumbleData } = message;
      if (rumbleData.strongMagnitude === 0 || rumbleData.weakMagnitude === 0) {
        Vibration.cancel();
      } else {
        Vibration.vibrate(rumbleData.duration / 10);
      }
    }
    if (type === 'nativeVibration') {
      if (isAdPlayingRef.current) {
        startSessionPlaytimeTracking();
      }
      const { rumbleData } = message;

      const isUsbMode = route.params?.isUsbMode || false;
      if (isUsbMode) {
        // console.log('isUsbMode:', isUsbMode);
        if (route.params?.usbController === DUALSENSE) {
          let weakMagnitude = rumbleData.weakMagnitude * 255;
          let strongMagnitude = rumbleData.strongMagnitude * 255;
          if (weakMagnitude > 255) {
            weakMagnitude = 255;
          }
          if (strongMagnitude > 255) {
            strongMagnitude = 255;
          }
          UsbRumbleManager.setDsController(
            16,
            124,
            16,
            0,
            0,
            0,
            strongMagnitude, // left motor
            weakMagnitude, // right motor
            settings.left_trigger_type || 0,
            settings.left_trigger_effects || [],
            settings.right_trigger_type || 0,
            settings.right_trigger_effects || [],
          );
        } else {
          let weakMagnitude = rumbleData.weakMagnitude * 32767;
          let strongMagnitude = rumbleData.strongMagnitude * 32767;
          let leftTrigger = rumbleData.leftTrigger * 32767;
          let rightTrigger = rumbleData.rightTrigger * 32767;
          if (weakMagnitude > 32767) {
            weakMagnitude = 32767;
          }
          if (strongMagnitude > 32767) {
            strongMagnitude = 32767;
          }
          if (leftTrigger > 32767) {
            leftTrigger = 32767;
          }
          if (rightTrigger > 32767) {
            rightTrigger = 32767;
          }
          if (weakMagnitude > 0 || strongMagnitude > 0) {
            if (leftTrigger > 0 || rightTrigger > 0) {
              UsbRumbleManager.rumbleTriggers(leftTrigger, rightTrigger);
            } else {
              UsbRumbleManager.rumbleTriggers(0, 0);
            }
          } else {
            UsbRumbleManager.rumbleTriggers(0, 0);
          }
          UsbRumbleManager.rumble(weakMagnitude, strongMagnitude);

          if (rumbleData.duration < 20) {
            setTimeout(() => {
              UsbRumbleManager.rumble(0, 0);
              UsbRumbleManager.rumbleTriggers(0, 0);
            }, 300);
          }
        }
      } else {
        // Native android rumble
        let weakMagnitude = rumbleData.weakMagnitude * 100;
        let strongMagnitude = rumbleData.strongMagnitude * 100;
        let leftTrigger = rumbleData.leftTrigger * 100;
        let rightTrigger = rumbleData.rightTrigger * 100;
        const duration = Math.max(
          0,
          Math.min(10000, Math.floor(rumbleData.duration || 0)),
        );
        if (weakMagnitude > 100) {
          weakMagnitude = 100;
        }
        if (strongMagnitude > 100) {
          strongMagnitude = 100;
        }
        if (leftTrigger > 100) {
          leftTrigger = 100;
        }
        if (rightTrigger > 100) {
          rightTrigger = 100;
        }

        const shouldStop =
          weakMagnitude <= 0 &&
          strongMagnitude <= 0 &&
          leftTrigger <= 0 &&
          rightTrigger <= 0;
        if (shouldStop) {
          if (!isRumblingRef.current) {
            return;
          }
          isRumblingRef.current = false;
          setIsRumbling(false);
          lastRumbleValues.current = { weak: 0, strong: 0, lt: 0, rt: 0 };
          GamepadManager.vibrate(0, 0, 0, 0, 0, settings.rumble_intensity || 3);
          return;
        }

        const now = Date.now();
        const prev = lastRumbleValues.current;
        if (
          isRumblingRef.current &&
          now - lastRumbleTime.current < 35 &&
          Math.abs(weakMagnitude - prev.weak) < 4 &&
          Math.abs(strongMagnitude - prev.strong) < 4 &&
          Math.abs(leftTrigger - prev.lt) < 4 &&
          Math.abs(rightTrigger - prev.rt) < 4
        ) {
          return;
        }

        isRumblingRef.current = true;
        setIsRumbling(true);
        lastRumbleTime.current = now;
        lastRumbleValues.current = {
          weak: weakMagnitude,
          strong: strongMagnitude,
          lt: leftTrigger,
          rt: rightTrigger,
        };
        GamepadManager.vibrate(
          duration > 0 ? duration : 30,
          weakMagnitude,
          strongMagnitude,
          leftTrigger,
          rightTrigger,
          settings.rumble_intensity || 3,
        );
      }
    }
    if (type === 'audioVibration' && !isRumblingRef.current) {
      GamepadManager.vibrate(30, 10, 0, 0, 0, settings.rumble_intensity || 3);
    }
    if (type === 'performance') {
      const oldPerf = performance;
      const perf = message;

      if (oldPerf) {
        if (
          (!perf.br || perf.br === '--') &&
          oldPerf.br &&
          oldPerf.br !== '--'
        ) {
          perf.br = oldPerf.br;
        }
        if (
          (!perf.decode || perf.decode === '--') &&
          oldPerf.decode &&
          oldPerf.decode !== '--'
        ) {
          perf.decode = oldPerf.decode;
        }
      }
      if (sessionStartTimeRef.current > 0) {
        const elapsed = Math.max(
          0,
          Math.floor((Date.now() - sessionStartTimeRef.current) / 1000),
        );
        const limit = sessionLimitSecondsRef.current;
        const playtimeStr = formatDuration(elapsed);
        if (limit > 3600) {
          const remaining = Math.max(0, limit - elapsed);
          perf.playtimeFormatted = `${playtimeStr} · ${formatRemainingPlaytimeShort(
            remaining,
          )}`;
        } else if (limit > 0) {
          perf.playtimeFormatted = `${playtimeStr} / ${formatDuration(limit)}`;
        } else {
          perf.playtimeFormatted = playtimeStr;
        }
      }
      if (showPerformance) {
        setPerformance(perf);
      }
      if (perf && String(settings.show_session_report) === 'true') {
        sessionStatsTracker.recordSample({
          rtt: perf.rtt,
          bitrate: perf.br,
          packetLoss: perf.pl,
          jitter: perf.jit,
          fps: perf.fps,
          decode: perf.decode,
          resolution: perf.resolution,
          bytesReceived: perf.bytesReceived,
          bytesSent: perf.bytesSent,
        });
      }
    }
    if (type === 'connectionstate') {
      // Toggle microphone
      if (
        connectState === CONNECTED &&
        (message === 'new' || message === 'connecting')
      ) {
        return;
      }
      setConnectState(message);
      if (message === CONNECTED) {
        if (!sessionStartTimeRef.current) {
          sessionStartTimeRef.current = Date.now();
        }
        if (!isConnected.current) {
          const gameTitle =
            route.params?.gameTitle ||
            route.params?.titleItem?.ProductTitle ||
            route.params?.titleItem?.titleName ||
            route.params?.titleItem?.Title ||
            (route.params?.streamType === 'cloud' ? 'Xbox Cloud Gaming' : 'Xbox Console');

          const titleItem = route.params?.titleItem;
          let rawPoster =
            titleItem?.Image_Tile?.URL ||
            titleItem?.details?.heroUrl ||
            titleItem?.hero ||
            titleItem?.superHeroArt ||
            titleItem?.Image_Poster?.URL ||
            titleItem?.details?.posterUrl ||
            titleItem?.poster ||
            titleItem?.box_art;

          let gamePoster = '';
          if (rawPoster) {
            gamePoster = rawPoster.startsWith('http')
              ? rawPoster
              : rawPoster.startsWith('//')
                ? `https:${rawPoster}`
                : `https://${rawPoster}`;
          }

          sessionStatsTracker.startSession({
            gameTitle,
            gamePoster,
            sessionId: route.params?.sessionId,
            streamType: route.params?.streamType,
            accountTier: route.params?.accountTier,
            codec: settings?.codec,
            resolution:
              settings?.resolution === 1081
                ? '1080p HQ'
                : settings?.resolution
                  ? `${settings.resolution}p`
                  : undefined,
          });

          ToastAndroid.show(t('Connected'), ToastAndroid.SHORT);

          if (settings.coop) {
            setTimeout(() => {
              ToastAndroid.show(t('CoopTips'), ToastAndroid.SHORT);
            }, 3000);
          }
        }
        isConnected.current = true;
      }
      // Alway show virtual gamepad
      if (message === CONNECTED && settings.show_virtual_gamead) {
        setShowVirtualGamepad(true);
      }
      if (message === CONNECTED) {
        PipManager?.setAutoPipEnabled?.(
          !Platform.isTV && !!settings.picture_in_picture,
        );
      }

      // Alway show performance
      if (message === CONNECTED && settings.show_performance) {
        setShowPerformance(true);

        if (settings.gamepad_kernal === 'Web') {
          handleToggleWebviewPerformance();
        }
      }
    }
    if (type === 'exit') {
      handleExit();
    }
    if (type === 'timeoutExit') {
      /* Timeout, almost is connectionstate is failed,
         this situation we should refresh all tokens to make new connection.
       */
      handleTimeoutExit();
    }
    if (type === 'sendChatSdp') {
      streamApi.sendChatSdp(message).then(sdpResponse => {
        log.info('sendChatSdp.exchangeResponse:', sdpResponse);
        const sdpDetails = JSON.parse(sdpResponse.exchangeResponse);
        postData2Webview('sendChatSdpEnd', sdpDetails);
      });
    }
    if (type === 'FsrStarted') {
      ToastAndroid.show(t('FSR started'), ToastAndroid.SHORT);
    }
  };

  const handleToggleWebviewPerformance = () => {
    if (!showPerformance) {
      postData2Webview('showPerformance', {});
    } else {
      postData2Webview('hidePerformance', {});
    }
  };

  const clearMacroTimers = () => {
    macroSequenceTimersRef.current.forEach(timeoutId =>
      clearTimeout(timeoutId),
    );
    macroSequenceTimersRef.current = [];
    isMacroLoopRunningRef.current = false;
    Array.from(activeMacroButtonsRef.current).forEach(button => {
      gpState[button] = 0;
    });
    activeMacroButtonsRef.current.clear();
    Array.from(activeMacroSticksRef.current).forEach(stick => {
      if (stick === 'right') {
        gpState.RightThumbXAxis = 0;
        gpState.RightThumbYAxis = 0;
      } else {
        gpState.LeftThumbXAxis = 0;
        gpState.LeftThumbYAxis = 0;
      }
    });
    activeMacroSticksRef.current.clear();
  };

  const runMacroSteps = (rawSteps: any) => {
    const allowedButtons = new Set<string>(VIRTUAL_MACRO_ALLOWED_BUTTONS);
    const steps = normalizeMacroSteps(
      rawSteps,
      DEFAULT_VIRTUAL_MACRO_SHORT_STEPS,
    );
    let accumulatedDelay = 0;

    const schedule = (delay: number, fn: () => void) => {
      const timeoutId = setTimeout(() => {
        fn();
        macroSequenceTimersRef.current = macroSequenceTimersRef.current.filter(
          item => item !== timeoutId,
        );
      }, delay);
      macroSequenceTimersRef.current.push(timeoutId);
    };

    steps.forEach(step => {
      const duration = Math.max(30, Number(step.durationMs) || 80);
      const waitAfter = Math.max(0, Number(step.waitAfterMs) || 0);

      if (step.type === 'stick') {
        const stick = step.stick === 'right' ? 'right' : 'left';
        const x = Math.max(-1, Math.min(1, Number(step.x) || 0));
        const y = Math.max(-1, Math.min(1, Number(step.y) || 0));

        schedule(accumulatedDelay, () => {
          activeMacroSticksRef.current.add(stick);
          if (stick === 'right') {
            gpState.RightThumbXAxis = x;
            gpState.RightThumbYAxis = y;
          } else {
            gpState.LeftThumbXAxis = x;
            gpState.LeftThumbYAxis = y;
          }
        });

        schedule(accumulatedDelay + duration, () => {
          activeMacroSticksRef.current.delete(stick);
          if (stick === 'right') {
            gpState.RightThumbXAxis = 0;
            gpState.RightThumbYAxis = 0;
          } else {
            gpState.LeftThumbXAxis = 0;
            gpState.LeftThumbYAxis = 0;
          }
        });

        accumulatedDelay += duration + waitAfter;
        return;
      }

      const stepButtons = Array.isArray(step?.buttons)
        ? step.buttons.filter((button: string) => allowedButtons.has(button))
        : [];

      if (!stepButtons.length) {
        return;
      }

      schedule(accumulatedDelay, () => {
        stepButtons.forEach((button: string) => {
          activeMacroButtonsRef.current.add(button);
          gpState[button] = 1;
        });
      });

      schedule(accumulatedDelay + duration, () => {
        stepButtons.forEach((button: string) => {
          activeMacroButtonsRef.current.delete(button);
          gpState[button] = 0;
        });
      });

      accumulatedDelay += duration + waitAfter;
    });

    return accumulatedDelay;
  };

  const handleMacroPressIn = () => {
    const shortSteps = Array.isArray(settings.virtual_macro_short_press_steps)
      ? settings.virtual_macro_short_press_steps
      : [];
    const longSteps = Array.isArray(settings.virtual_macro_long_press_steps)
      ? settings.virtual_macro_long_press_steps
      : [];
    const rawSteps = shortSteps.length ? shortSteps : longSteps;
    if (settings.virtual_macro_loop_enabled) {
      if (isMacroLoopRunningRef.current) {
        clearMacroTimers();
        return;
      }

      clearMacroTimers();
      isMacroLoopRunningRef.current = true;
      const interval = normalizeMacroLoopIntervalMs(
        settings.virtual_macro_loop_interval_ms,
      );
      const runLoop = () => {
        if (!isMacroLoopRunningRef.current) {
          return;
        }
        const totalDuration = runMacroSteps(rawSteps);
        if (!totalDuration) {
          clearMacroTimers();
          return;
        }
        const delay = Math.max(30, totalDuration + interval);
        const timeoutId = setTimeout(() => {
          macroSequenceTimersRef.current =
            macroSequenceTimersRef.current.filter(item => item !== timeoutId);
          runLoop();
        }, delay);
        macroSequenceTimersRef.current.push(timeoutId);
      };
      runLoop();
      return;
    }

    clearMacroTimers();
    runMacroSteps(rawSteps);

    if (settings.vibration) {
      Vibration.vibrate(20);
    }
  };

  const handleMacroPressOut = () => { };

  // Virtual gamepad press
  const handleButtonPressIn = name => {
    const names = Array.isArray(name) ? name : [name];
    if (names.length === 1 && names[0] === VIRTUAL_MACRO_BUTTON_NAME) {
      handleMacroPressIn();
      return;
    }

    let shouldVibrate = false;
    // console.log('handleButtonPressIn:', name);
    names.forEach(item => {
      const hold_buttons = settings.hold_buttons || [];
      if (hold_buttons.includes(item)) {
        gpState[item] = gpState[item] === 1 ? 0 : 1;
        return;
      }
      gpState[item] = 1;
      shouldVibrate = true;
    });

    if (shouldVibrate && settings.vibration) {
      Vibration.vibrate(30);
    }
  };

  const handleButtonPressOut = name => {
    const names = Array.isArray(name) ? name : [name];
    if (names.length === 1 && names[0] === VIRTUAL_MACRO_BUTTON_NAME) {
      handleMacroPressOut();
      return;
    }

    // Hold button
    const hold_buttons = settings.hold_buttons || [];
    names.forEach(item => {
      if (hold_buttons.includes(item)) {
        return;
      }
      setTimeout(() => {
        // console.log('handleButtonPressOut:', name);
        gpState[item] = 0;
      }, 50);
    });
  };

  // Virtual gamepad move joystick
  const handleStickMove = (id, data) => {
    // console.log('handleStickMove:', id, data);
    let leveledX: any = data.x;
    let leveledY: any = -data.y;

    if (typeof leveledX === 'number') {
      leveledX = leveledX.toFixed(2);
    }
    if (typeof leveledY === 'number') {
      leveledY = leveledY.toFixed(2);
    }

    if (id === 'right') {
      const vx = Number(leveledX);
      const vy = Number(-leveledY);
      physicalRightStick.current = { x: vx, y: vy };
      if (Math.abs(vx) > 0.05 || Math.abs(vy) > 0.05) {
        isRightstickMoving.current = true;
      } else {
        isRightstickMoving.current = false;
      }
      gpState.RightThumbXAxis = Math.max(
        -1,
        Math.min(1, Number((vx + gyroStick.current.x).toFixed(3))),
      );
      gpState.RightThumbYAxis = Math.max(
        -1,
        Math.min(1, Number((vy + gyroStick.current.y).toFixed(3))),
      );
    } else {
      gpState.LeftThumbXAxis = Number(leveledX);
      gpState.LeftThumbYAxis = Number(-leveledY);
    }
  };

  const requestVirtualGamepad = () => {
    const isNativeLikeKernel =
      settings.gamepad_kernal === 'Native' || settings.gamepad_kernal === 'SDL';
    // Close
    if (showVirtualGamepad) {
      clearMacroTimers();
      setShowVirtualGamepad(false);
      if (!isNativeLikeKernel) {
        timer.current && clearInterval(timer.current);
      }
    } else {
      setShowVirtualGamepad(true);
      if (!isNativeLikeKernel) {
        timer.current = setInterval(() => {
          postData2Webview('gamepad', gpState);
        }, 1000 / settings.polling_rate);
      }
    }
  };

  const requestExit = () => {
    clearMacroTimers();
    setShowPerformance(false);
    setShowVirtualGamepad(false);
    postData2Webview('disconnect', {});
    setShowModal(false);
    if (settings.sensor) {
      SensorModule.stopSensor();
      GamepadSensorModule.stopSensor();
    }
  };

  const background = {
    borderless: false,
    color: 'rgba(255, 255, 255, 0.2)',
    foreground: true,
  };

  const handleDisplayOptionsChange = React.useCallback(
    options => {
      postData2Webview('refreshVideo', options);
      settings.display_options = options;
      // setSettings(settings);
      saveSettings(settings);
    },
    [settings],
  );

  const handleFSRDisplayOptionsChange = React.useCallback(
    options => {
      postData2Webview('adjustSharpness', options.sharpness);
      settings.fsr_display_options = options;
      saveSettings(settings);
    },
    [settings],
  );

  const handleAudioChange = React.useCallback(value => {
    postData2Webview('adjustVolume', value);
    setVolume(value);
  }, []);

  const getActiveProfileName = React.useCallback(() => {
    return settings.custom_virtual_gamepad || LIVE_GAMEPAD_PROFILE;
  }, [settings.custom_virtual_gamepad]);

  const handleOpenGamepadEditor = () => {
    setEditorProfile(getActiveProfileName());
    setShowGamepadEditor(true);
  };

  const handleSaveGamepadLayout = (layout: ButtonConfig[]) => {
    const profileName = editorProfile || getActiveProfileName();
    saveGamepadLayout(profileName, layout);
    if (!settings.custom_virtual_gamepad) {
      settings.custom_virtual_gamepad = profileName;
    }
    saveSettings(settings);
    setSettings({ ...settings });
    setGamepadLayoutVersion(prev => prev + 1);
    setShowVirtualGamepad(true);
    setShowGamepadEditor(false);
  };

  const renderVirtualGamepad = () => {
    if (isInPictureInPicture || !showVirtualGamepad) {
      return null;
    }
    const useCustomVirtualGamepad = settings.custom_virtual_gamepad !== '';
    if (useCustomVirtualGamepad) {
      return (
        <CustomVirtualGamepad
          title={settings.custom_virtual_gamepad}
          opacity={settings.virtual_gamepad_opacity}
          onPressIn={handleButtonPressIn}
          onPressOut={handleButtonPressOut}
          onStickMove={handleStickMove}
          refreshKey={gamepadLayoutVersion}
        />
      );
    } else {
      return (
        <VirtualGamepad
          opacity={settings.virtual_gamepad_opacity}
          onPressIn={handleButtonPressIn}
          onPressOut={handleButtonPressOut}
          onStickMove={handleStickMove}
        />
      );
    }
  };

  if (settings.coop) {
    settings.gamepad_kernal = 'Web';
  }

  const isNativeLikeKernel =
    settings.gamepad_kernal === 'Native' || settings.gamepad_kernal === 'SDL';

  let playtimeDescription = '';
  if (sessionStartTimeRef.current > 0) {
    const elapsed = Math.max(
      0,
      Math.floor((Date.now() - sessionStartTimeRef.current) / 1000),
    );
    const playtimeStr = formatDuration(elapsed);
    const limit = sessionLimitSecondsRef.current;
    if (limit > 0) {
      const remaining = Math.max(0, limit - elapsed);
      const remMin = Math.max(0, Math.ceil(remaining / 60));
      const leftLabel =
        remMin >= 60
          ? t('{{hours}}h {{min}}m left', {
            hours: Math.floor(remMin / 60),
            min: remMin % 60,
          })
          : t('{{min}} min left', { min: Math.max(1, remMin) });
      playtimeDescription =
        limit > 3600
          ? `${playtimeStr} (${leftLabel})`
          : `${playtimeStr} / ${formatDuration(limit)} (${leftLabel})`;
    } else {
      playtimeDescription = playtimeStr;
    }
  }

  return (
    <>
      {playtimeReminder.visible && !isInPictureInPicture && (
        <View style={styles.playtimeReminderBanner} pointerEvents="box-none">
          <View style={styles.playtimeReminderCard}>
            <Text style={styles.playtimeReminderIcon}>⚠️</Text>
            <View style={styles.playtimeReminderTextWrap}>
              <Text style={styles.playtimeReminderTitle}>
                {t('Session limit warning')}
              </Text>
              <Text style={styles.playtimeReminderMessage}>
                {t(
                  '{{min}} minutes remaining in this session. Save your progress soon!',
                  { min: playtimeReminder.minutes },
                )}
              </Text>
            </View>
            <IconButton
              icon="close"
              size={18}
              iconColor="#fff"
              onPress={() =>
                setPlaytimeReminder(prev => ({ ...prev, visible: false }))
              }
            />
          </View>
        </View>
      )}

      {!isInPictureInPicture && showPerformance && isNativeLikeKernel && (
        <PerfPanel performance={performance} />
      )}

      {renderVirtualGamepad()}

      <VirtualGamepadEditor
        visible={showGamepadEditor && !isInPictureInPicture}
        profileName={editorProfile || getActiveProfileName()}
        onSave={handleSaveGamepadLayout}
        onCancel={() => setShowGamepadEditor(false)}
      />

      <Portal>
        <Modal
          visible={showDisplayModal && !isInPictureInPicture}
          onDismiss={() => {
            setShowDisplayModal(false);
          }}
          contentContainerStyle={styles.modal}>
          <Card>
            <Card.Content>
              <Display
                options={settings.display_options}
                onChange={handleDisplayOptionsChange}
              />
            </Card.Content>
          </Card>
        </Modal>
      </Portal>

      <Portal>
        <Modal
          visible={showFSRDisplayModal && !isInPictureInPicture}
          onDismiss={() => {
            setShowFSRDisplayModal(false);
          }}
          contentContainerStyle={styles.modal}>
          <Card>
            <Card.Content>
              <FSRDisplay
                options={settings.fsr_display_options}
                onChange={handleFSRDisplayOptionsChange}
              />
            </Card.Content>
          </Card>
        </Modal>
      </Portal>

      <Portal>
        <Modal
          visible={showAudioModal && !isInPictureInPicture}
          onDismiss={() => {
            setShowAudioModal(false);
          }}
          contentContainerStyle={styles.modal}>
          <Card>
            <Card.Content>
              <Audio value={volume} onChange={handleAudioChange} />
            </Card.Content>
          </Card>
        </Modal>
      </Portal>

      <Portal>
        <Modal
          visible={showMessageModal && !isInPictureInPicture}
          onDismiss={() => {
            setShowMessageModal(false);
          }}
          contentContainerStyle={styles.modal}>
          <Card>
            <Card.Content>
              <TextInput
                label={t('Text')}
                value={message}
                onChangeText={text => setMessage(text)}
              />
              <Button
                mode="contained"
                loading={messageSending}
                style={{ marginTop: 10 }}
                onPress={handleSendMessage}>
                {t('Send')}
              </Button>
            </Card.Content>
          </Card>
        </Modal>
      </Portal>

      <Portal>
        <Modal
          visible={showModal && !isInPictureInPicture}
          onDismiss={() => handleCloseModal()}
          contentContainerStyle={styles.modal}>
          <Card>
            <Card.Content>
              <ScrollView style={{ maxHeight: modalMaxHeight }}>
                <List.Section>
                  {connectState === CONNECTED && Boolean(playtimeDescription) && (
                    <List.Item
                      title={`⏱️ ${t('Session Playtime')}`}
                      description={playtimeDescription}
                      background={background}
                    />
                  )}
                  {connectState === CONNECTED && (
                    <List.Item
                      title={t('Toggle Performance')}
                      background={background}
                      onPress={() => {
                        if (settings.gamepad_kernal === 'Web') {
                          setShowPerformance(!showPerformance);
                          setTimeout(() => {
                            handleToggleWebviewPerformance();
                            webviewRef.current &&
                              // @ts-ignore
                              webviewRef.current.requestFocus();
                          }, 100);
                        } else {
                          setShowPerformance(!showPerformance);
                        }
                        handleCloseModal();
                      }}
                    />
                  )}

                  {connectState === CONNECTED && isNativeLikeKernel && (
                    <List.Item
                      title={t('Toggle Virtual Gamepad')}
                      background={background}
                      onPress={() => {
                        requestVirtualGamepad();
                        handleCloseModal();
                      }}
                    />
                  )}

                  {connectState === CONNECTED &&
                    isNativeLikeKernel &&
                    showVirtualGamepad && (
                      <List.Item
                        title={t('Edit Virtual Gamepad')}
                        background={background}
                        onPress={() => {
                          handleCloseModal();
                          handleOpenGamepadEditor();
                        }}
                      />
                    )}

                  {connectState === CONNECTED && (
                    <List.Item
                      title={t('Display settings')}
                      background={background}
                      onPress={() => {
                        if (settings.fsr) {
                          setShowFSRDisplayModal(true);
                        } else {
                          setShowDisplayModal(true);
                        }
                        handleCloseModal();
                      }}
                    />
                  )}

                  {connectState === CONNECTED &&
                    settings.enable_audio_control && (
                      <List.Item
                        title={t('Audio_volume_title')}
                        background={background}
                        onPress={() => {
                          setShowAudioModal(true);
                          handleCloseModal();
                        }}
                      />
                    )}

                  {connectState === CONNECTED && settings.enable_microphone && (
                    <List.Item
                      title={
                        openMicro ? t('Close Microphone') : t('Open Microphone')
                      }
                      background={background}
                      onPress={() => {
                        setOpenMicro(!openMicro);
                        if (!openMicro) {
                          postData2Webview('openMicro', {});
                        } else {
                          postData2Webview('closeMicro', {});
                        }
                        handleCloseModal();
                      }}
                    />
                  )}

                  {connectState === CONNECTED && (
                    <List.Item
                      title={t('Press Nexus')}
                      background={background}
                      onPress={() => {
                        if (isNativeLikeKernel) {
                          gpState.Nexus = 1;
                          setTimeout(() => {
                            gpState.Nexus = 0;
                          }, 120);
                        } else {
                          postData2Webview('pressNexus', {});
                        }
                        handleCloseModal();
                      }}
                    />
                  )}
                  {connectState === CONNECTED &&
                    route.params?.streamType !== 'cloud' && (
                      <List.Item
                        title={t('Long press Nexus')}
                        background={background}
                        onPress={() => {
                          if (isNativeLikeKernel) {
                            gpState.Nexus = 1;
                            setTimeout(() => {
                              gpState.Nexus = 0;
                            }, 1000);
                          } else {
                            postData2Webview('longPressNexus', {});
                          }
                          handleCloseModal();
                        }}
                      />
                    )}

                  {connectState === CONNECTED &&
                    route.params?.streamType !== 'cloud' && (
                      <List.Item
                        title={t('Send text')}
                        background={background}
                        onPress={() => {
                          setShowMessageModal(true);
                          handleCloseModal();
                        }}
                      />
                    )}

                  {connectState === CONNECTED &&
                    settings.power_on &&
                    route.params?.streamType !== 'cloud' && (
                      <List.Item
                        title={t('Disconnect and power off')}
                        background={background}
                        onPress={() => {
                          setNeedPoweroff(true);
                          requestExit();
                        }}
                      />
                    )}

                  <List.Item
                    title={t('Disconnect')}
                    background={background}
                    onPress={requestExit}
                  />
                  <List.Item
                    title={t('Cancel')}
                    background={background}
                    onPress={() => handleCloseModal()}
                  />
                </List.Section>
              </ScrollView>
            </Card.Content>
          </Card>
        </Modal>
      </Portal>

      {settings.show_menu && !isInPictureInPicture && (
        <View style={styles.quickMenu}>
          <IconButton
            icon="menu"
            size={28}
            onPress={() => {
              setShowModal(true);
            }}
          />
        </View>
      )}

      {loading && !isInPictureInPicture && (
        <Spinner
          loading={true}
          text={loadingText}
          cancelable={true}
          closeCb={() => {
            setLoading(false);
            requestExit();
          }}
        />
      )}

      <View style={{ flex: 1 }} renderToHardwareTextureAndroid={true}>
        <WebView
          ref={instance => {
            // @ts-ignore
            webviewRef.current = instance;
          }}
          source={{ uri }}
          originWhitelist={['*']}
          javaScriptEnabled={true}
          cacheEnabled={false}
          setSupportMultipleWindows={false}
          mediaPlaybackRequiresUserAction={false}
          allowsFullscreenVideo={true}
          allowsInlineMediaPlayback={true}
          androidLayerType={'hardware'}
          injectedJavaScriptObject={{
            settings,
            streamDimensions: streamDimensions(settings.resolution),
            streamType: route.params?.streamType,
            inputTouch: settings.native_touch,
          }}
          onMessage={event => {
            handleWebviewMessage(event);
          }}
        />
      </View>
    </>
  );
}

const styles = StyleSheet.create({
  card: {
    width: 300,
    padding: 5,
  },
  modal: {
    // backgroundColor: 'rgba(0, 0, 0, 0.5)',
    marginLeft: '32%',
    marginRight: '32%',
  },
  backdrop: {
    backgroundColor: 'rgba(0, 0, 0, 0.5)',
  },
  title: {
    paddingBottom: 10,
  },
  content: {
    paddingTop: 10,
  },
  quickMenu: {
    position: 'absolute',
    right: 5,
    bottom: 5,
    zIndex: 10,
  },
  playtimeReminderBanner: {
    position: 'absolute',
    top: 24,
    left: 0,
    right: 0,
    alignItems: 'center',
    zIndex: 999,
  },
  playtimeReminderCard: {
    flexDirection: 'row',
    alignItems: 'center',
    backgroundColor: 'rgba(20, 20, 20, 0.94)',
    borderRadius: 8,
    borderWidth: 1.5,
    borderColor: '#E6A23C',
    paddingVertical: 8,
    paddingHorizontal: 16,
    maxWidth: '90%',
    shadowColor: '#000',
    shadowOffset: { width: 0, height: 4 },
    shadowOpacity: 0.5,
    shadowRadius: 8,
    elevation: 8,
  },
  playtimeReminderIcon: {
    fontSize: 22,
    marginRight: 10,
  },
  playtimeReminderTextWrap: {
    flexShrink: 1,
    marginRight: 8,
  },
  playtimeReminderTitle: {
    color: '#E6A23C',
    fontSize: 13,
    fontWeight: 'bold',
  },
  playtimeReminderMessage: {
    color: '#FFFFFF',
    fontSize: 12,
    marginTop: 2,
  },
});

export default StreamScreen;

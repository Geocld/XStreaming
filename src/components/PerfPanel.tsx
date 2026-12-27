import React from 'react';
import {NativeModules, Pressable, StyleSheet, View} from 'react-native';
import {Text} from 'react-native-paper';
import {useTranslation} from 'react-i18next';
import {isWfgBackend} from '../common/frameGenBackend';
import {frameGenQualityKey} from '../common/frameGenQuality';
import {formatStreamResolution} from '../common/streamDimensions';
import {getSettings} from '../store/settingStore';
import {getXcloudRegionFlag} from '../common/settings/xcloud';

const {BatteryModule} = NativeModules;

type Props = {
  performance: any;
  streamType?: string;
  onClose?: () => void;
};

const PerfPanel: React.FC<Props> = ({
  performance = {},
  streamType,
  onClose,
}) => {
  const {t} = useTranslation();
  const settings = getSettings();
  const [battery, setBattery] = React.useState(100);
  const batteryInterval = React.useRef<any>(null);

  const isHorizon = settings.performance_style;
  const metricStyle = isHorizon ? styles.metricH : undefined;
  const xcloudRegionFlag =
    streamType === 'cloud' ? getXcloudRegionFlag(settings.force_region_ip) : '';
  const rttLabel = `${t('RTT')}${
    xcloudRegionFlag ? `(${xcloudRegionFlag})` : ''
  }`;
  const framegen = performance.framegen;
  const hasFrameGenFps =
    framegen &&
    (framegen.rawFps !== undefined ||
      framegen.generatedFps !== undefined ||
      framegen.totalFps !== undefined);
  const rawFramegenFps = Number(framegen?.rawFps);
  const generatedFramegenFps = Number(framegen?.generatedFps);
  const totalFramegenFps = Number(framegen?.totalFps);
  const isWfgFramegen = isWfgBackend(framegen?.backend);
  const requestedFactor = settings.framegen_multiplier;
  const selectedFactor = framegen?.multiplier;
  const targetFactor = requestedFactor || selectedFactor;
  const postedFactor = framegen?.postedMultiplier;
  const displayHz = Math.round(framegen?.displayHz);
  const refreshText =
    displayHz > 0 && Number.isFinite(displayHz) ? ` · ${displayHz} Hz` : '';
  const inputFps = settings.stream_fps || framegen?.detectedFps;
  const canReduceFlow =
    settings.framegen_model === 0 &&
    settings.framegen_quality > 0 &&
    (settings.stream_fps === 60 || framegen?.detectedFps === 60);
  const limitHint =
    !isWfgFramegen &&
    !framegen?.failureReason &&
    (framegen?.limitReason === 'processing'
      ? t('LsfgSlow')
      : framegen?.limitReason === 'queue'
      ? t('LsfgQueue')
      : framegen?.limitReason === 'skipping'
      ? t('LsfgSkipping')
      : framegen?.limitReason === 'refresh' &&
        requestedFactor === 0 &&
        selectedFactor === 1 &&
        !(displayHz >= inputFps * 2 && inputFps > 0)
      ? t('LsfgRefresh')
      : '');
  const lsfgFactor =
    Number.isFinite(postedFactor) && postedFactor < targetFactor
      ? `${targetFactor}× → ${t('LsfgPosted')} ${postedFactor.toFixed(1)}×`
      : requestedFactor && requestedFactor !== selectedFactor
      ? `${requestedFactor}× → ${selectedFactor}×`
      : `${selectedFactor}×`;
  const framegenModeText = isWfgFramegen
    ? ` · ${t(
        framegen.backend === 'wfg_fast'
          ? 'FrameGenBackendWfgFast'
          : 'FrameGenBackendWfgBalance',
      )} · 2×`
    : framegen?.multiplier > 0
    ? ` · ${framegen?.kernel || 'LSFG'} ${lsfgFactor}${refreshText}`
    : '';
  const formatFps = (fps: number) =>
    Number.isFinite(fps) && fps >= 0 ? fps.toFixed(1) : '-1';
  const fpsText =
    hasFrameGenFps && Number.isFinite(totalFramegenFps) && totalFramegenFps >= 0
      ? `${t('FPS')}: ${formatFps(totalFramegenFps)} (${formatFps(
          rawFramegenFps,
        )}+${formatFps(generatedFramegenFps)})`
      : isWfgFramegen
      ? `${t('FPS')}: …`
      : `${t('FPS')}: ${performance.fps || '-1'}`;

  React.useEffect(() => {
    const getBattery = () => {
      BatteryModule.getBatteryLevel()
        .then((level: any) => {
          if (level) {
            setBattery(Number(level));
          } else {
            setBattery(-1);
          }
        })
        .catch((e: any) => {
          console.log(e);
        });
    };
    getBattery();

    // Catch battery every 2 mins
    batteryInterval.current = setInterval(getBattery, 2 * 60 * 1000);

    return () => {
      batteryInterval.current && clearInterval(batteryInterval.current);
    };
  }, []);

  const renderBattery = (level: number) => {
    if (level < 20) {
      return `🪫: ${level}%`;
    } else {
      return `🔋: ${level}%`;
    }
  };

  const resolutionText = formatStreamResolution(
    settings.resolution,
    performance.resolution,
    performance.fsrOutput,
    settings.render_engine === 'web' && settings.fsr,
  );

  return (
    <View
      style={[
        isHorizon ? styles.containerH : styles.containerV,
        {opacity: settings.performance_opacity || 0.7},
      ]}>
      <View style={isHorizon ? styles.wrapperH : styles.wrapperV}>
        <View style={metricStyle}>
          <Text style={styles.text}>{resolutionText || '-1'}</Text>
        </View>
        {performance.playtimeFormatted ? (
          <View style={metricStyle}>
            <Text style={styles.text}>⏱️ {performance.playtimeFormatted}</Text>
          </View>
        ) : null}
        <View style={metricStyle}>
          <Text style={styles.text}>
            {rttLabel}: {performance.rtt || '-1'}
          </Text>
        </View>
        <View style={metricStyle}>
          <Text style={styles.text}>
            {t('JIT')}: {performance.jit || '-1'}
          </Text>
        </View>
        <View style={metricStyle}>
          <Text style={styles.text}>
            {fpsText}
            {framegenModeText}
            {!isWfgFramegen && framegen?.multiplier > 1
              ? ` ${t(frameGenQualityKey(settings.framegen_quality))}`
              : ''}
            {framegen?.auto
              ? ` · ${t('Auto')} ${framegen.detectedFps || '…'} FPS`
              : isWfgFramegen && framegen.inputFps
              ? ` · ${framegen.inputFps} FPS`
              : ''}
          </Text>
        </View>
        <View style={metricStyle}>
          <Text style={styles.text}>
            {t('FD')}: {performance.fl || '-1'}
          </Text>
        </View>
        <View style={metricStyle}>
          <Text style={styles.text}>
            {t('PL')}: {performance.pl || '-1'}
          </Text>
        </View>
        <View style={metricStyle}>
          <Text style={styles.text}>
            {t('Bitrate')}: {performance.br || '-1'}
          </Text>
        </View>
        <View style={metricStyle}>
          <Text style={styles.text}>
            {t('DT')}: {performance.decode || '-1'}
          </Text>
        </View>
        {battery > -1 && (
          <View style={metricStyle}>
            <Text style={styles.text}>{renderBattery(battery)}</Text>
          </View>
        )}
        {isHorizon && onClose ? (
          <Pressable
            accessibilityRole="button"
            accessibilityLabel={t('Close')}
            hitSlop={6}
            onPress={onClose}
            style={({pressed}) => [
              styles.closeButton,
              styles.closeButtonH,
              pressed && styles.closeButtonPressed,
            ]}>
            <Text style={styles.closeText}>×</Text>
          </Pressable>
        ) : null}
        {!isHorizon && onClose ? (
          <Pressable
            accessibilityRole="button"
            accessibilityLabel={t('Close')}
            hitSlop={6}
            onPress={onClose}
            style={({pressed}) => [
              styles.closeButton,
              styles.closeButtonV,
              pressed && styles.closeButtonPressed,
            ]}>
            <Text style={styles.closeText}>×</Text>
          </Pressable>
        ) : null}
      </View>
      {!!limitHint && (
        <Text style={styles.failure}>
          {limitHint}
          {framegen.limitReason !== 'refresh' &&
            (canReduceFlow ? t('LsfgTryPerformance') : t('LsfgTryLower'))}
        </Text>
      )}
      {!!framegen?.failureReason && (
        <Text selectable style={styles.failure}>
          {t('FrameGenFallback')} · {framegen.failureReason}
        </Text>
      )}
    </View>
  );
};

const styles = StyleSheet.create({
  containerH: {
    flex: 1,
    justifyContent: 'flex-start',
    alignItems: 'center',
    position: 'absolute',
    top: 0,
    left: 0,
    width: '100%',
    zIndex: 5,
  },
  wrapperH: {
    backgroundColor: 'rgba(0, 0, 0, 0.5)',
    width: '100%',
    paddingHorizontal: 4,
    paddingVertical: 2,
    flexDirection: 'row',
    flexWrap: 'wrap',
    justifyContent: 'center',
    alignItems: 'center',
  },
  metricH: {
    maxWidth: '100%',
    flexShrink: 1,
    marginHorizontal: 3,
  },
  containerV: {
    maxWidth: '100%',
    flex: 1,
    justifyContent: 'flex-start',
    position: 'absolute',
    top: 0,
    left: 0,
    zIndex: 5,
    padding: 5,
  },
  wrapperV: {
    backgroundColor: 'rgba(0, 0, 0, 0.5)',
    paddingVertical: 2,
    paddingLeft: 2,
    paddingRight: 26,
    position: 'relative',
  },
  closeButton: {
    width: 20,
    height: 20,
    borderRadius: 10,
    alignItems: 'center',
    justifyContent: 'center',
    backgroundColor: 'rgba(255, 255, 255, 0.12)',
  },
  closeButtonH: {
    flexShrink: 0,
    marginHorizontal: 3,
  },
  closeButtonV: {
    position: 'absolute',
    top: 2,
    right: 2,
  },
  closeButtonPressed: {
    backgroundColor: 'rgba(255, 255, 255, 0.28)',
  },
  closeText: {
    color: '#fff',
    fontSize: 17,
    lineHeight: 19,
    fontWeight: '500',
  },
  failure: {
    alignSelf: 'center',
    maxWidth: '98%',
    paddingHorizontal: 6,
    paddingVertical: 3,
    fontSize: 12,
    color: '#ffda90',
    backgroundColor: 'rgba(0, 0, 0, 0.85)',
  },
  text: {
    fontSize: 8,
    lineHeight: 14,
    color: '#fff',
  },
});

export default PerfPanel;

import React from 'react';
import {StyleSheet, View, NativeModules} from 'react-native';
import {Text} from 'react-native-paper';
import {useTranslation} from 'react-i18next';
import {getSettings} from '../store/settingStore';
import {getXcloudRegionFlag} from '../common/settings/xcloud';

const {BatteryModule} = NativeModules;

type Props = {
  performance: any;
  streamType?: string;
  portrait?: boolean;
  onMeasuredHeight?: (height: number) => void;
};

const PerfPanel: React.FC<Props> = ({
  performance = {},
  streamType,
  portrait = false,
  onMeasuredHeight,
}) => {
  const {t} = useTranslation();
  const settings = getSettings();
  const [battery, setBattery] = React.useState(100);
  const batteryInterval = React.useRef<any>(null);

  const isHorizon = settings.performance_style;
  // In portrait, wrap the horizontal single-row layout onto multiple centered
  // lines so long stats no longer overflow the screen width.
  const wrapInPortrait = !!portrait && isHorizon;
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
  const formatFps = (fps: number) =>
    Number.isFinite(fps) && fps >= 0 ? fps.toFixed(1) : '-1';
  const fpsText =
    hasFrameGenFps && Number.isFinite(totalFramegenFps) && totalFramegenFps >= 0
      ? `${t('FPS')}: ${formatFps(totalFramegenFps)} (${formatFps(
          rawFramegenFps,
        )}+${formatFps(generatedFramegenFps)})`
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

  let resolutionText = '';
  if (performance.resolution) {
    resolutionText = performance.resolution;
    if (settings.resolution === 1081) {
      if (settings.fsr) {
        resolutionText = resolutionText + '(HQ + FSR)';
      } else {
        resolutionText = resolutionText + '(HQ)';
      }
    } else {
      if (settings.fsr) {
        resolutionText = resolutionText + '(FSR)';
      }
    }
  }

  return (
    <View
      onLayout={
        portrait
          ? e => onMeasuredHeight?.(e.nativeEvent.layout.height)
          : undefined
      }
      style={[
        isHorizon ? styles.containerH : styles.containerV,
        portrait && isHorizon && styles.containerHPortrait,
        {opacity: settings.performance_opacity || 0.7},
      ]}>
      <View
        style={[
          isHorizon ? styles.wrapperH : styles.wrapperV,
          wrapInPortrait && styles.wrapperHWrap,
        ]}>
        <View>
          <Text style={styles.text}>
            {resolutionText || '-1'} {isHorizon ? '| ' : ''}{' '}
          </Text>
        </View>
        {performance.playtimeFormatted ? (
          <View>
            <Text style={styles.text}>
              ⏱️ {performance.playtimeFormatted} {isHorizon ? '| ' : ''}
            </Text>
          </View>
        ) : null}
        <View>
          <Text style={styles.text}>
            {rttLabel}: {performance.rtt || '-1'} {isHorizon ? '| ' : ''}
          </Text>
        </View>
        <View>
          <Text style={styles.text}>
            {t('JIT')}: {performance.jit || '-1'} {isHorizon ? '| ' : ''}
          </Text>
        </View>
        <View>
          <Text style={styles.text}>
            {fpsText} {isHorizon ? '| ' : ''}
          </Text>
        </View>
        <View>
          <Text style={styles.text}>
            {t('FD')}: {performance.fl || '-1'} {isHorizon ? '| ' : ''}
          </Text>
        </View>
        <View>
          <Text style={styles.text}>
            {t('PL')}: {performance.pl || '-1'} {isHorizon ? '| ' : ''}
          </Text>
        </View>
        <View>
          <Text style={styles.text}>
            {t('Bitrate')}: {performance.br || '-1'} {isHorizon ? '| ' : ''}
          </Text>
        </View>
        <View>
          <Text style={styles.text}>
            {t('DT')}: {performance.decode || '-1'}
            {isHorizon ? ' | ' : ''}
          </Text>
        </View>
        {battery > -1 && (
          <View>
            <Text style={styles.text}>{renderBattery(battery)}</Text>
          </View>
        )}
      </View>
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
  containerHPortrait: {
    // Drop flex:1 from containerH so onLayout reports the real content height.
    flex: 0,
    paddingHorizontal: 2,
  },
  wrapperH: {
    backgroundColor: 'rgba(0, 0, 0, 0.5)',
    padding: 2,
    flexDirection: 'row',
  },
  wrapperHWrap: {
    flexWrap: 'wrap',
    justifyContent: 'center',
    alignItems: 'center',
    maxWidth: '100%',
  },
  containerV: {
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
    padding: 2,
  },
  text: {
    fontSize: 10,
    color: '#fff',
  },
});

export default PerfPanel;

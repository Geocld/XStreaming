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
  width?: number;
};

const PerfPanel: React.FC<Props> = ({
  performance = {},
  streamType,
  portrait = false,
  width = 0,
}) => {
  const {t} = useTranslation();
  const settings = getSettings();
  const [battery, setBattery] = React.useState(100);
  const batteryInterval = React.useRef<any>(null);

  const isHorizon = settings.performance_style;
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

  // Build the stat list once. In portrait the HUD is rendered as a single
  // centred Text inside a fixed-size black band: every dimension is a concrete
  // number, so it cannot collapse the way the previous flow / wrapping layouts
  // did (the band stayed black and the text was laid out with zero width).
  const statParts: string[] = [];
  statParts.push(resolutionText || '-1');
  if (performance.playtimeFormatted) {
    statParts.push(`⏱️ ${performance.playtimeFormatted}`);
  }
  statParts.push(`${rttLabel}: ${performance.rtt || '-1'}`);
  statParts.push(`${t('JIT')}: ${performance.jit || '-1'}`);
  statParts.push(fpsText);
  statParts.push(`${t('FD')}: ${performance.fl || '-1'}`);
  statParts.push(`${t('PL')}: ${performance.pl || '-1'}`);
  statParts.push(`${t('Bitrate')}: ${performance.br || '-1'}`);
  statParts.push(`${t('DT')}: ${performance.decode || '-1'}`);
  if (battery > -1) {
    statParts.push(renderBattery(battery));
  }

  if (portrait) {
    const bandWidth = Math.max(0, Math.round(width));
    // Horizontal style wraps onto ~3 lines, vertical style needs one row per
    // stat. Both are fixed sizes so the video area never shifts afterwards.
    const bandHeight = isHorizon ? 62 : 150;
    return (
      <View
        style={{
          width: bandWidth,
          height: bandHeight,
          backgroundColor: 'black',
          alignItems: 'center',
          justifyContent: 'center',
        }}>
        <Text
          style={{
            width: Math.max(0, bandWidth - 8),
            fontSize: 10,
            lineHeight: 13,
            color: '#fff',
            textAlign: 'center',
          }}
          numberOfLines={isHorizon ? 4 : 11}>
          {statParts.join(isHorizon ? '  |  ' : '\n')}
        </Text>
      </View>
    );
  }

  return (
    <View
      style={[
        isHorizon ? styles.containerH : styles.containerV,
        {opacity: settings.performance_opacity || 0.7},
      ]}>
      <View style={isHorizon ? styles.wrapperH : styles.wrapperV}>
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
  wrapperH: {
    backgroundColor: 'rgba(0, 0, 0, 0.5)',
    padding: 2,
    flexDirection: 'row',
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

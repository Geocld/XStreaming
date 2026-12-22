import React, {useEffect, useRef} from 'react';
import {
  Animated,
  Easing,
  Platform,
  StyleSheet,
  View,
  useWindowDimensions,
} from 'react-native';
import Svg, {
  Circle,
  Defs,
  Ellipse,
  LinearGradient,
  Path,
  RadialGradient,
  Rect,
  Stop,
} from 'react-native-svg';
import {normalizeHexColor, shiftColor} from '../utils/themeColor';

type Props = {
  isLight: boolean;
  primaryColor?: string;
};

const BACKGROUND_OVERDRAW = 96;

const usePalette = (isLight: boolean, primaryColor?: string) => {
  const primary = normalizeHexColor(primaryColor, '#107C10');

  if (isLight) {
    return {
      base: '#FCFBFF',
      start: '#FCFBFF',
      mid: '#F4F3FA',
      end: '#FFFFFF',
      primary,
      primarySoft: shiftColor(primary, 0.55),
      secondary: '#8D7BD8',
      accent: '#5AA9E6',
      hazeOpacity: 0.42,
      lineOpacity: 0.38,
      particleOpacity: 0.48,
    };
  }

  return {
    base: '#10121B',
    start: '#10121B',
    mid: '#181827',
    end: '#0B0E15',
    primary: shiftColor(primary, 0.38),
    primarySoft: shiftColor(primary, 0.12),
    secondary: '#8D7BD8',
    accent: '#5AA9E6',
    hazeOpacity: 0.27,
    lineOpacity: 0.36,
    particleOpacity: 0.52,
  };
};

type SceneProps = {
  width: number;
  height: number;
  palette: ReturnType<typeof usePalette>;
};

type FlowLayerProps = SceneProps & {
  alternate?: boolean;
};

const BaseLayer = ({width, height, palette}: SceneProps) => (
  <Svg width={width} height={height} viewBox={`0 0 ${width} ${height}`}>
    <Defs>
      <LinearGradient id="ambientBase" x1="0" y1="0" x2="1" y2="1">
        <Stop offset="0" stopColor={palette.start} />
        <Stop offset="0.52" stopColor={palette.mid} />
        <Stop offset="1" stopColor={palette.end} />
      </LinearGradient>
      <RadialGradient id="ambientCorner" cx="50%" cy="50%" rx="50%" ry="50%">
        <Stop offset="0" stopColor={palette.primarySoft} stopOpacity="0.24" />
        <Stop offset="0.52" stopColor={palette.primarySoft} stopOpacity="0.08" />
        <Stop offset="1" stopColor={palette.primarySoft} stopOpacity="0" />
      </RadialGradient>
    </Defs>
    <Rect width={width} height={height} fill="url(#ambientBase)" />
    <Ellipse
      cx={width * 0.82}
      cy={height * 0.08}
      rx={width * 0.7}
      ry={height * 0.28}
      fill="url(#ambientCorner)"
    />
  </Svg>
);

const HazeLayer = ({width, height, palette}: SceneProps) => (
  <Svg width={width} height={height} viewBox={`0 0 ${width} ${height}`}>
    <Defs>
      <RadialGradient id="hazePrimary" cx="50%" cy="50%" rx="50%" ry="50%">
        <Stop offset="0" stopColor={palette.primary} stopOpacity="0.58" />
        <Stop offset="0.46" stopColor={palette.primary} stopOpacity="0.2" />
        <Stop offset="1" stopColor={palette.primary} stopOpacity="0" />
      </RadialGradient>
      <RadialGradient id="hazeSecondary" cx="50%" cy="50%" rx="50%" ry="50%">
        <Stop offset="0" stopColor={palette.secondary} stopOpacity="0.4" />
        <Stop offset="0.5" stopColor={palette.secondary} stopOpacity="0.12" />
        <Stop offset="1" stopColor={palette.secondary} stopOpacity="0" />
      </RadialGradient>
    </Defs>
    <Ellipse
      cx={width * 0.76}
      cy={height * 0.28}
      rx={width * 0.58}
      ry={height * 0.2}
      fill="url(#hazePrimary)"
      opacity={palette.hazeOpacity}
      transform={`rotate(-14 ${width * 0.76} ${height * 0.28})`}
    />
    <Ellipse
      cx={width * 0.2}
      cy={height * 0.78}
      rx={width * 0.54}
      ry={height * 0.22}
      fill="url(#hazeSecondary)"
      opacity={palette.hazeOpacity * 0.8}
      transform={`rotate(16 ${width * 0.2} ${height * 0.78})`}
    />
  </Svg>
);

const FlowLayer = ({
  width,
  height,
  palette,
  alternate = false,
}: FlowLayerProps) => (
  <Svg width={width} height={height} viewBox={`0 0 ${width} ${height}`}>
    <Defs>
      <LinearGradient
        id={alternate ? 'flowLineAlternate' : 'flowLine'}
        x1="0"
        y1="0"
        x2="1"
        y2="1">
        <Stop offset="0" stopColor={palette.primary} stopOpacity="0" />
        <Stop offset="0.42" stopColor={palette.primary} stopOpacity="0.72" />
        <Stop offset="0.7" stopColor={palette.accent} stopOpacity="0.5" />
        <Stop offset="1" stopColor={palette.accent} stopOpacity="0" />
      </LinearGradient>
    </Defs>
    <Path
      d={
        alternate
          ? `M ${-width * 0.2} ${height * 0.3}
             C ${width * 0.16} ${height * 0.43},
               ${width * 0.62} ${height * 0.16},
               ${width * 1.18} ${height * 0.3}`
          : `M ${-width * 0.2} ${height * 0.3}
             C ${width * 0.16} ${height * 0.17},
               ${width * 0.62} ${height * 0.44},
               ${width * 1.18} ${height * 0.3}`
      }
      stroke={alternate ? 'url(#flowLineAlternate)' : 'url(#flowLine)'}
      strokeWidth={1.8}
      strokeLinecap="round"
      fill="none"
      opacity={palette.lineOpacity}
    />
    <Path
      d={
        alternate
          ? `M ${-width * 0.16} ${height * 0.68}
             C ${width * 0.28} ${height * 0.82},
               ${width * 0.7} ${height * 0.51},
               ${width * 1.14} ${height * 0.68}`
          : `M ${-width * 0.16} ${height * 0.68}
             C ${width * 0.28} ${height * 0.52},
               ${width * 0.7} ${height * 0.84},
               ${width * 1.14} ${height * 0.68}`
      }
      stroke={alternate ? 'url(#flowLineAlternate)' : 'url(#flowLine)'}
      strokeWidth={2.4}
      strokeLinecap="round"
      fill="none"
      opacity={palette.lineOpacity * 0.72}
    />
    <Path
      d={
        alternate
          ? `M ${width * 0.14} ${height * 1.05}
             C ${width * 0.4} ${height * 0.78},
               ${width * 0.36} ${height * 0.4},
               ${width * 0.86} ${height * 0.06}`
          : `M ${width * 0.14} ${height * 1.05}
             C ${width * 0.02} ${height * 0.7},
               ${width * 0.58} ${height * 0.48},
               ${width * 0.86} ${height * 0.06}`
      }
      stroke={alternate ? 'url(#flowLineAlternate)' : 'url(#flowLine)'}
      strokeWidth={1}
      strokeDasharray="3 12"
      strokeLinecap="round"
      fill="none"
      opacity={palette.lineOpacity * 0.68}
    />
  </Svg>
);

const ParticleLayer = ({width, height, palette}: SceneProps) => {
  const particles = [
    [0.12, 0.18, 2.8],
    [0.82, 0.2, 2.2],
    [0.66, 0.42, 3.2],
    [0.18, 0.58, 2.1],
    [0.86, 0.72, 2.7],
    [0.38, 0.84, 2.4],
    [0.92, 0.46, 1.8],
    [0.28, 0.36, 1.7],
    [0.58, 0.68, 2],
  ];

  return (
    <Svg width={width} height={height} viewBox={`0 0 ${width} ${height}`}>
      {particles.map(([x, y, radius], index) => (
        <Circle
          key={`particle-${index}`}
          cx={width * x}
          cy={height * y}
          r={radius}
          fill={index % 2 === 0 ? palette.primary : palette.accent}
          opacity={palette.particleOpacity}
        />
      ))}
    </Svg>
  );
};

const XboxSymbolBackground = ({isLight, primaryColor}: Props) => {
  const {width, height: windowHeight} = useWindowDimensions();
  const height = windowHeight + BACKGROUND_OVERDRAW;
  const palette = usePalette(isLight, primaryColor);
  const drift = useRef(new Animated.Value(0)).current;
  const counterDrift = useRef(new Animated.Value(0)).current;
  const breathe = useRef(new Animated.Value(0)).current;
  const animationsDisabled = Platform.isTV;

  useEffect(() => {
    if (animationsDisabled) {
      return;
    }

    const animations = [
      Animated.loop(
        Animated.sequence([
          Animated.timing(drift, {
            toValue: 1,
            duration: 9000,
            easing: Easing.inOut(Easing.sin),
            useNativeDriver: true,
            isInteraction: false,
          }),
          Animated.timing(drift, {
            toValue: 0,
            duration: 9000,
            easing: Easing.inOut(Easing.sin),
            useNativeDriver: true,
            isInteraction: false,
          }),
        ]),
      ),
      Animated.loop(
        Animated.sequence([
          Animated.timing(counterDrift, {
            toValue: 1,
            duration: 7000,
            easing: Easing.inOut(Easing.sin),
            useNativeDriver: true,
            isInteraction: false,
          }),
          Animated.timing(counterDrift, {
            toValue: 0,
            duration: 7000,
            easing: Easing.inOut(Easing.sin),
            useNativeDriver: true,
            isInteraction: false,
          }),
        ]),
      ),
      Animated.loop(
        Animated.sequence([
          Animated.timing(breathe, {
            toValue: 1,
            duration: 4000,
            easing: Easing.inOut(Easing.sin),
            useNativeDriver: true,
            isInteraction: false,
          }),
          Animated.timing(breathe, {
            toValue: 0,
            duration: 4000,
            easing: Easing.inOut(Easing.sin),
            useNativeDriver: true,
            isInteraction: false,
          }),
        ]),
      ),
    ];

    animations.forEach(animation => animation.start());
    return () => animations.forEach(animation => animation.stop());
  }, [animationsDisabled, breathe, counterDrift, drift]);

  if (animationsDisabled) {
    return (
      <View
        pointerEvents="none"
        style={[styles.background, {backgroundColor: palette.base}]}
      />
    );
  }

  return (
    <View pointerEvents="none" style={styles.background}>
      <BaseLayer width={width} height={height} palette={palette} />
      <Animated.View
        style={[
          styles.layer,
          {
            opacity: breathe.interpolate({
              inputRange: [0, 1],
              outputRange: [0.78, 1],
            }),
            transform: [
              {
                translateX: drift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [-14, 16],
                }),
              },
              {
                translateY: drift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [9, -10],
                }),
              },
              {
                scale: breathe.interpolate({
                  inputRange: [0, 1],
                  outputRange: [1, 1.035],
                }),
              },
            ],
          },
        ]}>
        <HazeLayer width={width} height={height} palette={palette} />
      </Animated.View>
      <Animated.View
        style={[
          styles.layer,
          {
            opacity: counterDrift.interpolate({
              inputRange: [0, 1],
              outputRange: [0.9, 0.28],
            }),
            transform: [
              {
                translateX: counterDrift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [-10, 12],
                }),
              },
              {
                translateY: counterDrift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [-6, 8],
                }),
              },
              {
                scaleY: counterDrift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [0.96, 1.04],
                }),
              },
            ],
          },
        ]}>
        <FlowLayer width={width} height={height} palette={palette} />
      </Animated.View>
      <Animated.View
        style={[
          styles.layer,
          {
            opacity: counterDrift.interpolate({
              inputRange: [0, 1],
              outputRange: [0.18, 0.82],
            }),
            transform: [
              {
                translateX: counterDrift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [10, -12],
                }),
              },
              {
                translateY: counterDrift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [7, -7],
                }),
              },
              {
                scaleY: counterDrift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [1.04, 0.96],
                }),
              },
            ],
          },
        ]}>
        <FlowLayer
          width={width}
          height={height}
          palette={palette}
          alternate
        />
      </Animated.View>
      <Animated.View
        style={[
          styles.layer,
          {
            opacity: breathe.interpolate({
              inputRange: [0, 1],
              outputRange: [0.46, 0.72],
            }),
            transform: [
              {
                translateY: drift.interpolate({
                  inputRange: [0, 1],
                  outputRange: [6, -8],
                }),
              },
            ],
          },
        ]}>
        <ParticleLayer width={width} height={height} palette={palette} />
      </Animated.View>
    </View>
  );
};

const styles = StyleSheet.create({
  background: {
    ...StyleSheet.absoluteFillObject,
    bottom: -BACKGROUND_OVERDRAW,
    overflow: 'hidden',
  },
  layer: {
    ...StyleSheet.absoluteFillObject,
  },
});

export default React.memo(XboxSymbolBackground);

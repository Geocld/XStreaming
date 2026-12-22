import React from 'react';
import {
  requireNativeComponent,
  StyleProp,
  ViewProps,
  ViewStyle,
} from 'react-native';

type Props = ViewProps & {
  style?: StyleProp<ViewStyle>;
  streamURL: string;
  objectFit?: 'contain' | 'cover';
  mirror?: boolean;
  zOrder?: number;
  videoFormat?: string;
  flow: 'balance' | 'fast';
  bypass?: boolean;
  videoFps?: number;
  fsrEnabled?: boolean;
  fsrSharpness?: number;
  enhancementMode?: 'off' | 'sharp' | 'natural';
};

const NativeRTCWfgVideoView =
  requireNativeComponent<Props>('RTCWfgVideoView');

const RTCWfgView: React.FC<Props> = props => (
  <NativeRTCWfgVideoView {...props} />
);

export default RTCWfgView;

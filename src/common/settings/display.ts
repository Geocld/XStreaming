import {frameGenQualityKeys} from '../frameGenQuality';
import {FRAME_GEN_BACKENDS, frameGenBackendKey} from '../frameGenBackend';
import i18next from '../../i18n';

const {t} = i18next;

const display = [
  {
    name: 'resolution',
    type: 'radio',
    title: t('Resolution'),
    description: '720P / 1080P / 1080P (HQ) / 1440P (2K)',
    tips: t('resolutionTips'),
    data: [
      {value: 720, text: '720P'},
      {value: 1080, text: '1080P'},
      {value: 1081, text: '1080P (HQ)'},
      {value: 1440, text: '1440P (2K)'},
    ],
  },
  {
    name: 'fsr',
    type: 'radio',
    title: t('FSR'),
    description: t('FSR_desc'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
  {
    name: 'framegen_backend',
    type: 'radio',
    title: t('FrameGenBackendTitle'),
    description: t('FrameGenBackendDesc'),
    data: FRAME_GEN_BACKENDS.map(value => ({
      value,
      text: t(frameGenBackendKey(value)),
    })),
  },
  {
    name: 'smart_frame_generation_dll',
    type: 'action',
    title: t('ImportLosslessDll'),
    description: t('LosslessDllImportDesc'),
  },
  {
    name: 'lsfg_preset',
    type: 'radio',
    title: t('LsfgPreset'),
    description: t('LsfgPresetHelp'),
  },
  {
    name: 'smart_frame_generation',
    type: 'radio',
    title: t('SmartFrameGenerationTitle'),
    description: t('SmartFrameGenerationDesc'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
  {
    name: 'framegen_multiplier',
    type: 'radio',
    title: t('FrameGenMultiplier'),
    description: t('FrameGenMultiplierDesc'),
    data: [
      {value: 0, text: t('Auto')},
      {value: 2, text: '2×'},
      {value: 3, text: '3×'},
      {value: 4, text: '4×'},
    ],
  },
  {
    name: 'framegen_model',
    type: 'radio',
    title: t('LsfgModel'),
    description: t('LosslessDllImportDesc'),
    data: [
      {value: 0, text: 'LSFG 4.0 · Lossless.dll'},
      {value: 1, text: 'LSFG 3.1 · lsfg-vk.dll'},
    ],
  },
  {
    name: 'framegen_guard',
    type: 'radio',
    title: t('LsfgEdge'),
    description: t('LsfgEdgeHelp'),
    data: [
      {value: 0, text: t('LsfgOff')},
      {value: 2, text: t('LsfgLite')},
      {value: 1, text: t('LsfgOn')},
    ],
  },
  {
    name: 'framegen_precision',
    type: 'radio',
    title: 'LSFG · FP32 / FP16',
    description: t('LsfgHalfHelp'),
    data: [
      {value: 0, text: 'FP32'},
      {value: 1, text: 'FP16'},
    ],
  },
  {
    name: 'framegen_pyramid',
    type: 'radio',
    title: t('PyramidMode'),
    description: t('PyramidHelp'),
    data: [
      {value: 0, text: t('Auto')},
      {value: 1, text: t('PyramidOriginal')},
      {value: 2, text: t('PyramidTiled')},
    ],
  },
  {
    name: 'framegen_quality',
    type: 'radio',
    title: t('FrameGenQualityTitle'),
    description: t('FrameGenQualityDesc'),
    data: frameGenQualityKeys.map((key, value) => ({
      value,
      text: `${t(key)} (${[75, 85, 100][value]}%)`,
    })),
  },
  {
    name: 'stream_fps',
    type: 'radio',
    title: t('StreamInputFpsTitle'),
    description: t('StreamInputFpsDesc'),
    data: [
      {value: 0, text: t('Auto') + ' (30 / 60)'},
      {value: 60, text: '60 FPS'},
      {value: 30, text: '30 FPS'},
    ],
  },
  {
    name: 'video_format',
    type: 'radio',
    title: t('Video stream format'),
    description: t(
      'Select video stream format, if you want video fullscreen, please select Stretch or Zoom',
    ),
    data: [
      {value: '', text: t('Aspect ratio')},
      {value: 'Stretch', text: t('Stretch')},
      {value: 'Zoom', text: t('Zoom')},
      {value: '16:10', text: '16:10'},
      {value: '18:9', text: '18:9'},
      {value: '20:9', text: '20:9'},
      {value: '21:9', text: '21:9'},
      {value: '4:3', text: '4:3'},
    ],
  },
  {
    name: 'picture_in_picture',
    type: 'radio',
    title: t('Picture in picture'),
    description: t('PictureInPictureDesc'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
  {
    name: 'native_portrait_mode',
    type: 'radio',
    title: t('Native portrait mode'),
    description: t('NativePortraitModeDesc'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
  {
    name: 'native_low_latency_decoder',
    type: 'radio',
    title: t('Ultra low latency decoding'),
    description: t('UltraLowLatencyDecoderDesc'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
  {
    name: 'xhome_bitrate_mode',
    type: 'radio',
    title: t('Host stream bitrate'),
    description: t(
      'Set the host streaming bitrate (Note: Higher bitrate is not always better; the final bitrate will be determined by streaming negotiation)',
    ),
    data: [
      {value: 'auto', text: t('Auto')},
      {value: 'custom', text: t('Custom')},
    ],
  },
  {
    name: 'xcloud_bitrate_mode',
    type: 'radio',
    title: t('Cloud stream bitrate'),
    description: t(
      'Set the cloud streaming bitrate (Note: Higher bitrate is not always better; the final bitrate will be determined by streaming negotiation)',
    ),
    data: [
      {value: 'auto', text: t('Auto')},
      {value: 'custom', text: t('Custom')},
    ],
  },
  {
    name: 'codec',
    type: 'radio',
    title: t('Codec'),
    description: t(
      'If your device supports newer codecs, it can reduce the video bandwidth requirements',
    ),
    data: [
      {value: '', text: 'Auto'},
      // {value: 'video/AV1', text: 'AV1'},
      // {value: 'video/VP9', text: 'VP9'},
      // {value: '', text: 'H265'},
      // {value: 'video/VP8', text: 'VP8'},
      {value: 'video/H264-4d', text: 'H264-High'},
      {value: 'video/H264-42e', text: 'H264-Medium'},
      {value: 'video/H264-420', text: 'H264-Low'},
      // {value: 'video/flexfec-03', text: 'flexfec-03'},
      // {value: 'video/ulpfec', text: 'ulpfec'},
      // {value: 'video/rtx', text: 'rtx'},
      // {value: 'video/red', text: 'red'},
    ],
  },
  // {
  //   name: 'fsr_sharpness',
  //   type: 'slider',
  //   min: 0,
  //   max: 20,
  //   step: 1,
  //   title: t('fsr_sharpness_title'),
  //   description: t('fsr_sharpness_desc'),
  //   data: [],
  // },
  {
    name: 'show_performance',
    type: 'radio',
    title: t('Show performance'),
    description: t('Always display the performance panel'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
  {
    name: 'performance_style',
    type: 'radio',
    title: t('Performance show style'),
    description: t('Setting performance show style'),
    data: [
      {value: true, text: t('Horizon')},
      {value: false, text: t('Vertical')},
    ],
  },
  {
    name: 'performance_opacity',
    type: 'slider',
    min: 0.1,
    max: 1,
    step: 0.1,
    title: t('Performance_opacity_title'),
    description: t('Performance_opacity_desc'),
    data: [],
  },
  {
    name: 'show_menu',
    type: 'radio',
    title: t('show_menu_title'),
    description: t('show_menu_desc'),
    data: [
      {value: false, text: t('Disable')},
      {value: true, text: t('Enable')},
    ],
  },
];

export default display;

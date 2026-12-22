import {frameGenQualityKeys} from '../frameGenQuality';
import {FRAME_GEN_BACKENDS, frameGenBackendKey} from '../frameGenBackend';
import {
  guardChoices,
  supportsControl,
  type FrameGenProfile,
} from '../frameGenControls';
import type {FrameGenBackend} from '../frameGenBackend';

export function frameGenSettings(
  profile: FrameGenProfile,
  backend: FrameGenBackend,
  t: (key: string) => string,
) {
  const dedicated = profile === 'vulkan31';
  const wfg = profile === 'wfg';
  const engine = t(frameGenBackendKey(backend));
  const model =
    profile === 'lsfg4' ? '4.0' : dedicated ? '3.1 Vulkan' : '3.1 Classic';
  const items = [
    {
      name: 'smart_frame_generation',
      type: 'radio',
      title: t('SmartFrameGenerationTitle'),
      description: wfg ? t('WfgModeHelp') : t('SmartFrameGenerationDesc'),
      data: [
        {value: false, text: t('Disable')},
        {value: true, text: t('Enable')},
      ],
    },
    {
      name: 'framegen_backend',
      type: 'radio',
      title: t('FrameGenBackendTitle'),
      description: wfg ? engine + ' · 2×' : engine,
      data: FRAME_GEN_BACKENDS.map(value => ({
        value,
        text: t(frameGenBackendKey(value)),
      })),
    },
    {
      name: 'lsfg_preset',
      type: 'radio',
      title: t('LsfgPreset'),
      description: t('LsfgPresetHelp'),
    },
    {
      name: 'smart_frame_generation_dll',
      type: 'action',
      title: t('ImportLosslessDll'),
      description: t('LosslessDllImportDesc'),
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
      name: 'framegen_model',
      type: 'radio',
      title: t('LsfgModel'),
      description:
        model +
        ' · ' +
        t(profile === 'lsfg4' ? 'LsfgQualityModel' : 'LsfgCompatModel'),
      data: [
        {value: 0, text: 'LSFG 4.0'},
        {value: 1, text: 'LSFG 3.1'},
      ],
    },
    {
      name: 'framegen_guard',
      type: 'radio',
      title: t('LsfgEdge'),
      description: t(dedicated ? 'LsfgEdgeHelp' : 'LsfgStaticEdgeHelp'),
      data: [
        {value: 0, text: t('LsfgOff')},
        {value: 2, text: t('LsfgLite')},
        {value: 1, text: t(dedicated ? 'LsfgFull' : 'LsfgOn')},
      ].filter(item => guardChoices(profile).includes(item.value)),
    },
    {
      name: 'framegen_precision',
      type: 'radio',
      title: 'LSFG · FP32 / FP16',
      description: t(dedicated ? 'LsfgHalfHelp' : 'Lsfg4HalfHelp'),
      data: [
        {value: 0, text: 'FP32'},
        {value: 1, text: 'FP16'},
      ],
    },
    {
      name: 'framegen_pyramid',
      type: 'radio',
      title: t('PyramidMode'),
      description: t(dedicated ? 'PyramidHelp' : 'Lsfg4PyramidHelp'),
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
      description: t(dedicated ? 'FrameGenQualityDesc' : 'LsfgFlowHelp'),
      data: frameGenQualityKeys.map((key, value) => ({
        value,
        text: `${t(key)} (${[75, 85, 100][value]}%)`,
      })),
    },
  ];
  return items.filter(item => supportsControl(profile, item.name));
}

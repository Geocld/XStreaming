export type SettingsGroupId =
  | 'bases'
  | 'xcloud'
  | 'display'
  | 'framegen'
  | 'gamepad'
  | 'vgamepad'
  | 'audio'
  | 'xhome'
  | 'sensor'
  | 'dualsense'
  | 'server'
  | 'others';

export type SettingsGroupDefinition = {
  id: SettingsGroupId;
  icon: string;
  titleKey: string;
  summaryKeys: string[];
};

export const SETTINGS_GROUPS: SettingsGroupDefinition[] = [
  {
    id: 'bases',
    icon: 'cog-outline',
    titleKey: 'BasesSettings',
    summaryKeys: ['App language', 'renderEngineTitle'],
  },
  {
    id: 'xcloud',
    icon: 'cloud-outline',
    titleKey: 'XcloudSettings',
    summaryKeys: ['Set region', 'Preview features'],
  },
  {
    id: 'display',
    icon: 'monitor',
    titleKey: 'DisplaySettings',
    summaryKeys: ['Resolution', 'Video stream format'],
  },
  {
    id: 'framegen',
    icon: 'motion-play-outline',
    titleKey: 'SmartFrameGenerationTitle',
    summaryKeys: ['FrameGenBackendTitle', 'StreamInputFpsTitle'],
  },
  {
    id: 'gamepad',
    icon: 'gamepad-variant-outline',
    titleKey: 'GamepadSettings',
    summaryKeys: ['Key mapping', 'Vibration'],
  },
  {
    id: 'vgamepad',
    icon: 'gesture-tap-button',
    titleKey: 'vGamepadSettings',
    summaryKeys: ['Virtual gamepad', 'Customize virtual buttons'],
  },
  {
    id: 'audio',
    icon: 'volume-high',
    titleKey: 'AudioSettings',
    summaryKeys: ['Audio bitrate', 'Audio_rumble_title'],
  },
  {
    id: 'xhome',
    icon: 'microsoft-xbox',
    titleKey: 'XchomeSettings',
    summaryKeys: ['Power on when streaming', 'Ipv6'],
  },
  {
    id: 'sensor',
    icon: 'axis-arrow',
    titleKey: 'SensorSettings',
    summaryKeys: ['gyroTitle', 'gyroTypeTitle'],
  },
  {
    id: 'dualsense',
    icon: 'controller-classic-outline',
    titleKey: 'DualSense',
    summaryKeys: [
      'DualSense_adaptive_trigger_left',
      'DualSense_adaptive_trigger_right',
    ],
  },
  {
    id: 'server',
    icon: 'server-network',
    titleKey: 'TurnServerSettings',
    summaryKeys: ['inner_server_title', 'TURN server'],
  },
  {
    id: 'others',
    icon: 'dots-horizontal-circle-outline',
    titleKey: 'Others',
    summaryKeys: ['Native touch', 'Device testing'],
  },
];

export const getSettingsGroup = (id?: string) =>
  SETTINGS_GROUPS.find(group => group.id === id);

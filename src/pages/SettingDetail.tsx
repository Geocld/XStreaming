import React from 'react';
import {
  StyleSheet,
  View,
  ScrollView,
  Alert,
  NativeModules,
  ToastAndroid,
  Platform,
} from 'react-native';
import {
  Button,
  RadioButton,
  Text,
  Divider,
  Card,
  useTheme,
} from 'react-native-paper';
import CookieManager from '@react-native-cookies/cookies';
import {useTranslation} from 'react-i18next';
import RNRestart from 'react-native-restart';
import Slider from '@react-native-community/slider';
import {useFocusEffect} from '@react-navigation/native';
import {useSelector} from 'react-redux';
import {getSettings, saveSettings} from '../store/settingStore';
import {
  currentPreset,
  DEFAULT_LSFG_PRESET_ID,
  lsfgPresets,
  presetOptions,
} from '../common/lsfgPresets';
import {readLsfgHints} from '../common/lsfgHints';
import {isWfgBackend} from '../common/frameGenBackend';
import {clearStreamToken} from '../store/streamTokenStore';
import {clearWebToken} from '../store/webTokenStore';
import {clearXcloudData} from '../store/xcloudStore';
import {clearConsolesData} from '../store/consolesStore';
import {
  useGamepadNavigation,
  useGamepadActiveState,
} from '../utils/useGamepadNavigation';
import GamepadFooterHints from '../components/GamepadFooterHints';

import bases from '../common/settings/bases';
import display from '../common/settings/display';
import framegen from '../common/settings/framegen';
import gamepad from '../common/settings/gamepad';
import vgamepad from '../common/settings/vgamepad';
import audio from '../common/settings/audio';
import xcloud from '../common/settings/xcloud';
import xhome from '../common/settings/xhome';
import sensor from '../common/settings/sensor';
import server from '../common/settings/server';
import others from '../common/settings/others';
import {
  DEFAULT_THEME_PRIMARY_COLOR,
  normalizeHexColor,
} from '../utils/themeColor';
import {
  getRegionIpForCloudName,
  getCloudNameForRegionIp,
} from '../utils/regionSync';

const {UsbRumbleManager} = NativeModules;
const {FrameGenAssetModule} = NativeModules;

function SettingDetailScreen({navigation, route}) {
  const {t} = useTranslation();
  const theme = useTheme();

  const [current, setCurrent] = React.useState<any>('');
  const [value, setValue] = React.useState<any>('');
  const [value2, setValue2] = React.useState<any>('');
  const [currentMetas, setCurrentMetas] = React.useState<any>(null);
  const [settings, setSettings] = React.useState<any>({});
  const [classic31, setClassic31] = React.useState('missing');
  const [importedDll, setImportedDll] = React.useState('');
  const [isImportingDll, setIsImportingDll] = React.useState(false);
  const regions = React.useRef<any>([]);
  const xgpuRegions = React.useRef<any>([]);

  const authentication = useSelector((state: any) => state.authentication);
  const streamingTokens = useSelector((state: any) => state.streamingTokens);
  regions.current = streamingTokens.xHomeToken?.getRegions() || [];

  if (streamingTokens.xCloudToken) {
    xgpuRegions.current = streamingTokens.xCloudToken?.getRegions() || [];
  }

  useFocusEffect(
    React.useCallback(() => {
      let active = true;
      if (FrameGenAssetModule?.getImportedDllName) {
        FrameGenAssetModule.getClassic31Status?.()
          .then((status: string) => {
            if (active) setClassic31(status);
          }).catch(() => {});
        FrameGenAssetModule.getImportedDllName()
          .then((name: string) => {
            if (active) setImportedDll(name || '');
          })
          .catch(() => {
            if (active) setImportedDll('');
          });
      } else {
        setImportedDll('');
      }
      return () => {
        active = false;
      };
    }, []),
  );

  const primaryColor = normalizeHexColor(
    settings.theme_primary_color,
    DEFAULT_THEME_PRIMARY_COLOR,
  );
  const heroCardStyle = React.useMemo(
    () => [styles.heroCard, {backgroundColor: theme.colors.primaryContainer}],
    [theme.colors.primaryContainer],
  );
  const heroDescStyle = React.useMemo(
    () => [styles.heroDesc, {color: theme.colors.onPrimaryContainer}],
    [theme.colors.onPrimaryContainer],
  );
  const heroHintStyle = React.useMemo(
    () => [
      styles.heroHint,
      {color: theme.colors.onPrimaryContainer, opacity: 0.8},
    ],
    [theme.colors.onPrimaryContainer],
  );

  React.useEffect(() => {
    if (Platform.isTV && route.params?.id === 'picture_in_picture') {
      navigation.goBack();
      return;
    }
    const _settings = getSettings();
    setSettings(_settings);

    if (route.params?.id) {
      const name = route.params.id;
      let currentVal = _settings[name];
      const settingsMeta = [
        ...bases,
        ...display,
        ...framegen,
        ...gamepad,
        ...vgamepad,
        ...audio,
        ...xcloud,
        ...xhome,
        ...sensor,
        ...server,
        ...others,
      ];
      let metas: any = {};
      settingsMeta.forEach(item => {
        if (item.name === name) {
          metas = item;
        }
      });

      if (name === 'lsfg_preset') {
        currentVal = currentPreset(_settings)?.id ?? DEFAULT_LSFG_PRESET_ID;
        metas = {...metas, data: presetOptions(t, {})};
        readLsfgHints().then(hints => {
          setImportedDll(hints.imported || '');
          setCurrentMetas((prev: any) => prev?.name === name
            ? {...prev, data: presetOptions(t, hints)} : prev);
        });
      }
      if (name === 'smart_frame_generation_dll') {
        currentVal = route.params?.model ?? 0;
      }
      if (name === 'framegen_guard') {
        const legacy = _settings.framegen_model === 1;
        metas = {
          ...metas,
          data: metas.data
            .filter((opt: any) => legacy || opt.value !== 2)
            .map((opt: any) =>
              legacy && opt.value === 1 ? {...opt, text: t('LsfgFull')} : opt,
            ),
        };
        if (!legacy && currentVal === 2) currentVal = 1;
      }
      if (name === 'xhome_bitrate_mode') {
        setValue2(_settings.xhome_bitrate);
      }
      if (name === 'xcloud_bitrate_mode') {
        setValue2(_settings.xcloud_bitrate);
      }
      if (name === 'audio_bitrate_mode') {
        setValue2(_settings.audio_bitrate);
      }

      if (name === 'signaling_home' || name === 'signaling_cloud') {
        const rs =
          name === 'signaling_home' ? regions.current : xgpuRegions.current;
        const rsName =
          name === 'signaling_home'
            ? 'signaling_home_name'
            : 'signaling_cloud_name';
        const rsValue = _settings[rsName];

        let _currentVal = '';

        rs.forEach(region => {
          if (region.name === rsValue) {
            _currentVal = region.name;
          }
        });

        if (!_currentVal) {
          rs.forEach(region => {
            if (region.isDefault) {
              _currentVal = region.name;
            }
          });
        }

        currentVal = _currentVal;
      }

      setValue(currentVal);
      setCurrent(name);
      setCurrentMetas(metas);
      navigation.setOptions({
        title: metas.title || '',
      });
    }
  }, [navigation, route.params?.id, route.params?.model]);

  const handleSaveSettings = () => {
    let settingValue: any = value;
    if (settingValue === 'true') settingValue = true;
    if (settingValue === 'false') settingValue = false;
    if (currentMetas?.name === 'theme_primary_color') {
      settingValue = normalizeHexColor(value, DEFAULT_THEME_PRIMARY_COLOR);
      setValue(settingValue);
    }

    if (currentMetas.name === 'locale') {
      settings.locale = settingValue;
      settings.locale_follow_system = false;
    } else if (
      currentMetas.name === 'signaling_home' ||
      currentMetas.name === 'signaling_cloud'
    ) {
      settings[
        currentMetas.name === 'signaling_home'
          ? 'signaling_home_name'
          : 'signaling_cloud_name'
      ] = settingValue;
      if (currentMetas.name === 'signaling_cloud') {
        const matchingIp = getRegionIpForCloudName(settingValue);
        if (matchingIp) {
          settings.force_region_ip = matchingIp;
        }
      }
    } else if (settings[current] !== undefined) {
      settings[current] = settingValue;
      if (current === 'force_region_ip') {
        const matchingCloud = getCloudNameForRegionIp(settingValue);
        if (matchingCloud) {
          settings.signaling_cloud_name = matchingCloud;
        }
      }
    }

    setSettings(settings);
    saveSettings(settings);
  };

  const file31 = classic31 === 'active' ? 'Lossless.dll' : 'lsfg-vk.dll';
  const modelFile = settings.framegen_model === 1 ? file31 : 'Lossless.dll';
  const selectedImported = importedDll.split(' · ').includes(modelFile);
  const importedFiles = importedDll.split(' · ').filter(Boolean);
  const importFile = value === 1 ? 'lsfg-vk.dll' : 'Lossless.dll';

  const openDllImport = (file: string) => {
    navigation.push('SettingDetail', {
      id: 'smart_frame_generation_dll',
      model: file === 'lsfg-vk.dll' ? 1 : 0,
    });
  };

  const showMissingDll = (file: string) => {
    Alert.alert(t('LsfgFileRequiredTitle'), t('LsfgFileRequired', {file}), [
      {text: t('Cancel'), style: 'cancel'},
      {text: t('GoToImport'), onPress: () => openDllImport(file)},
    ]);
  };

  const handleDllImport = async () => {
    if (isImportingDll) return;
    if (!FrameGenAssetModule?.importLosslessDll) {
      Alert.alert(t('Warning'), t('LosslessDllImportUnavailable'));
      return;
    }
    setIsImportingDll(true);
    try {
      const file = await FrameGenAssetModule.importLosslessDll(value === 1);
      const name = await FrameGenAssetModule.getImportedDllName().catch(
        () => (typeof file === 'string' ? file : ''),
      );
      setImportedDll(name);
      setValue(file === 'lsfg-vk.dll' ? 1 : 0);
      setClassic31(await FrameGenAssetModule.getClassic31Status());
      Alert.alert(
        t('Success'),
        t('LosslessDllImportSuccess', {
          file: typeof file === 'string' ? file : name,
        }),
      );
    } catch (error: any) {
      if (error?.code === 'USER_CANCEL') return;
      Alert.alert(
        t('Warning'),
        error?.code === 'WRONG_LSFG_FILE'
          ? t('LosslessDllWrongFile', {file: importFile})
          : error?.code === 'INCOMPATIBLE_LSFG_FILE'
          ? t('LosslessDllIncompatible', {file: importFile})
          : `${t('LosslessDllImportFailed')}: ${error?.message || ''}`,
      );
    } finally {
      setIsImportingDll(false);
    }
  };

  const handleSave = () => {
    if (
      currentMetas?.name === 'smart_frame_generation' &&
      (value === true || value === 'true') &&
      !isWfgBackend(settings.framegen_backend) &&
      !selectedImported
    ) {
      showMissingDll(modelFile);
      return;
    }

    if (
      currentMetas?.name === 'framegen_backend' &&
      !isWfgBackend(value) &&
      !selectedImported
    ) {
      showMissingDll(modelFile);
      return;
    }

    if (currentMetas?.name === 'framegen_model') {
      const file = value === 1 ? file31 : 'Lossless.dll';
      if (!importedFiles.includes(file)) {
        showMissingDll(file);
        return;
      }
    }

    if (currentMetas?.name === 'smart_frame_generation_dll') {
      handleDllImport();
      return;
    }

    if (currentMetas?.name === 'lsfg_preset') {
      const preset = lsfgPresets.find(p => p.id === value);
      if (!preset) {
        navigation.goBack();
        return;
      }
      const file = preset.values.framegen_model ? file31 : 'Lossless.dll';
      if (!importedFiles.includes(file)) {
        showMissingDll(file);
        return;
      }
      saveSettings({...getSettings(), ...preset.values, framegen_backend: 'lsfg'});
      ToastAndroid.show(t('Saved'), ToastAndroid.SHORT);
      navigation.goBack();
      return;
    }

    let shouldRestart = false;
    if (current === 'locale') {
      handleSaveSettings();
      restart();
    } else if (current === 'force_region_ip') {
      clearStreamToken();
      clearWebToken();
      clearXcloudData();
      clearConsolesData();
      handleSaveSettings();
      setTimeout(() => {
        restart();
      }, 500);
    } else if (current === 'use_msal_login') {
      clearStreamToken();
      clearWebToken();
      clearXcloudData();
      clearConsolesData();
      authentication._tokenStore.clear();
      CookieManager.clearAll();
      setTimeout(() => {
        restart();
      }, 500);
    } else if (current === 'preferred_game_language') {
      clearXcloudData();
    } else if (
      current === 'enable_stereo_audio' ||
      current === 'native_low_latency_decoder'
    ) {
      shouldRestart = true;
    } else if (current === 'xhome_bitrate_mode') {
      settings.xhome_bitrate_mode = value;
      settings.xhome_bitrate = value2;
    } else if (current === 'xcloud_bitrate_mode') {
      settings.xcloud_bitrate_mode = value;
      settings.xcloud_bitrate = value2;
    } else if (current === 'audio_bitrate_mode') {
      settings.audio_bitrate_mode = value;
      settings.audio_bitrate = value2;
    } else if (currentMetas.name === 'signaling_home') {
      regions.current.forEach(region => {
        if (region.name === value) {
          region.isDefault = true;
        } else {
          region.isDefault = false;
        }
      });
      settings.signaling_home_name = value;
    } else if (currentMetas.name === 'signaling_cloud') {
      xgpuRegions.current.forEach(region => {
        if (region.name === value) {
          region.isDefault = true;
        } else {
          region.isDefault = false;
        }
      });
      console.log('value:', value);
      settings.signaling_cloud_name = value;
    } else if (currentMetas.name === 'bind_usb_device') {
      UsbRumbleManager.setBindUsbDevice(value);
    } else if (currentMetas.name === 'gamepad_kernal') {
      settings.gamepad_maping = null;
      settings.native_gamepad_maping = null;
    }
    handleSaveSettings();
    ToastAndroid.show(t('Saved'), ToastAndroid.SHORT);
    navigation.goBack();
    if (shouldRestart) {
      setTimeout(() => {
        restart();
      }, 500);
    }
  };

  const restart = () => {
    setTimeout(() => {
      RNRestart.restart();
    }, 500);
  };

  const [isGamepadActive, setIsGamepadActive] = useGamepadActiveState();
  const [focusedIndex, setFocusedIndex] = React.useState(0);
  const scrollViewRef = React.useRef<ScrollView>(null);

  const isSliderType = currentMetas?.type === 'slider';
  const hasCustomBitrateSlider =
    (currentMetas?.name === 'xhome_bitrate_mode' ||
      currentMetas?.name === 'xcloud_bitrate_mode' ||
      currentMetas?.name === 'audio_bitrate_mode') &&
    value === 'custom';

  const optionsList = React.useMemo(() => {
    if (!currentMetas) return [];
    if (
      currentMetas.name === 'xhome_bitrate_mode' ||
      currentMetas.name === 'xcloud_bitrate_mode' ||
      currentMetas.name === 'audio_bitrate_mode'
    ) {
      return (currentMetas.data || []).map((item: any) => ({
        label: item.text,
        value: item.value,
      }));
    }
    if (
      currentMetas.name === 'signaling_home' ||
      currentMetas.name === 'signaling_cloud'
    ) {
      const rs =
        currentMetas.name === 'signaling_home'
          ? regions.current
          : xgpuRegions.current;
      return (rs || []).map((item: any) => ({
        label: item.name,
        value: item.name,
      }));
    }
    if (currentMetas.type === 'radio') {
      return (currentMetas.data || []).map((item: any) => ({
        label: item.text,
        value: item.value,
      }));
    }
    if (currentMetas.type === 'action') {
      return [
        {
          label: `LSFG 4.0${classic31 !== 'missing' ? ' + 3.1 Classic' : ''}\nLossless.dll · ${t(
            importedFiles.includes('Lossless.dll')
              ? 'LsfgFileImported'
              : 'LsfgFileNotImported',
          )}`,
          value: 0,
        },
        {
          label: `LSFG 3.1 Vulkan\nlsfg-vk.dll · ${t(
            importedFiles.includes('lsfg-vk.dll')
              ? 'LsfgFileImported'
              : 'LsfgFileNotImported',
          )}`,
          value: 1,
        },
      ];
    }
    if (currentMetas.type === 'color') {
      const colorOptions = Array.isArray(currentMetas.data)
        ? currentMetas.data
        : [];
      return colorOptions.map((item: any) => {
        const colorValue = normalizeHexColor(
          typeof item === 'string' ? item : item.value,
          DEFAULT_THEME_PRIMARY_COLOR,
        );
        return {
          label: typeof item === 'string' ? colorValue : item.text,
          value: colorValue,
        };
      });
    }
    return [];
  }, [currentMetas, importedDll, classic31, t]);

  const numOptions = optionsList.length;
  const hasDllGuide =
    currentMetas?.name === 'smart_frame_generation_dll';
  const isOptionDisabled = (_item: {value: any}) => false;
  const customSliderIndex = hasCustomBitrateSlider ? numOptions : -1;
  const canSwitch31 =
    hasDllGuide && classic31 !== 'missing' && importedFiles.includes('lsfg-vk.dll');
  const switch31Index = canSwitch31 ? numOptions : -1;
  const dllGuideIndex = hasDllGuide ? numOptions + Number(canSwitch31) : -1;
  const Footer = hasDllGuide ? View : React.Fragment;
  const showHints = isGamepadActive || Platform.isTV;
  const switch31 = async () => {
    if (isImportingDll) return;
    try {
      setClassic31(await FrameGenAssetModule.preferClassic31(classic31 !== 'active'));
    } catch (error: any) {
      Alert.alert(t('Warning'), String(error?.message || error));
    }
  };
  const saveButtonIndex = isSliderType
    ? 1
    : hasCustomBitrateSlider
    ? numOptions + 1
    : hasDllGuide ? dllGuideIndex + 1 : numOptions;
  const backButtonIndex = saveButtonIndex + 1;
  const totalTargets = backButtonIndex + 1;

  useGamepadNavigation({
    onUp: () => {
      setFocusedIndex(prev => Math.max(0, prev - 1));
    },
    onDown: () => {
      setFocusedIndex(prev => Math.min(totalTargets - 1, prev + 1));
    },
    onLeft: () => {
      if (isSliderType && focusedIndex === 0) {
        const step = currentMetas?.step || 1;
        const min = currentMetas?.min ?? 0;
        setValue((prev: number) =>
          parseFloat(Math.max(min, Number(prev) - step).toFixed(2)),
        );
      } else if (hasCustomBitrateSlider && focusedIndex === customSliderIndex) {
        setValue2((prev: number) => Math.max(1, Number(prev) - 1));
      } else if (focusedIndex === backButtonIndex) {
        setFocusedIndex(saveButtonIndex);
      }
    },
    onRight: () => {
      if (isSliderType && focusedIndex === 0) {
        const step = currentMetas?.step || 1;
        const max = currentMetas?.max ?? 100;
        setValue((prev: number) =>
          parseFloat(Math.min(max, Number(prev) + step).toFixed(2)),
        );
      } else if (hasCustomBitrateSlider && focusedIndex === customSliderIndex) {
        setValue2((prev: number) => Math.min(50, Number(prev) + 1));
      } else if (focusedIndex === saveButtonIndex) {
        setFocusedIndex(backButtonIndex);
      }
    },
    onSelect: () => {
      if (focusedIndex === switch31Index) {
        switch31();
      } else if (focusedIndex === dllGuideIndex) {
        navigation.navigate('LsfgDllGuide');
      } else if (focusedIndex === saveButtonIndex) {
        handleSave();
      } else if (focusedIndex === backButtonIndex) {
        navigation.goBack();
      } else if (!isSliderType && focusedIndex < numOptions) {
        const opt = optionsList[focusedIndex];
        if (opt && !isOptionDisabled(opt)) {
          setValue(opt.value);
        }
      }
    },
    onBack: () => {
      navigation.goBack();
    },
  });

  React.useEffect(() => {
    if (isGamepadActive || Platform.isTV) {
      const targetY = Math.max(0, focusedIndex * 52 - 100);
      scrollViewRef.current?.scrollTo({y: targetY, animated: true});
    }
  }, [focusedIndex, isGamepadActive]);

  const renderRadioItem = (
    item: {label: string; value: any; color?: string; uncheckedColor?: string},
    idx: number,
  ) => {
    const isOptionFocused =
      (isGamepadActive || Platform.isTV) && focusedIndex === idx;
    return (
      <View
        key={idx}
        style={[
          styles.optionItemWrap,
          isOptionFocused && styles.optionItemFocused,
        ]}>
        <RadioButton.Item
          label={item.label}
          value={item.value}
          disabled={isOptionDisabled(item)}
          color={item.color}
          uncheckedColor={item.uncheckedColor}
          labelStyle={
            isOptionFocused
              ? {color: theme.colors.primary, fontWeight: '700'}
              : undefined
          }
        />
      </View>
    );
  };

  const renderOptions = () => {
    if (!currentMetas) {
      return null;
    }
    if (currentMetas.type === 'action') {
      return (
        <View>
          <RadioButton.Group onValueChange={val => setValue(val)} value={value}>
            {optionsList.map((item, idx) => renderRadioItem(item, idx))}
          </RadioButton.Group>
          {canSwitch31 && (
            <Button
              icon="swap-horizontal"
              mode={showHints && focusedIndex === switch31Index ? 'contained' : 'outlined'}
              style={[
                styles.guideButton,
                showHints && focusedIndex === switch31Index && styles.tvButtonFocused,
              ]}
              disabled={isImportingDll}
              onPress={switch31}>
              {t('Lsfg31Backend', {file: file31})}
            </Button>
          )}
          <Text style={styles.actionStatus}>{t('LsfgImportTargetHelp')}</Text>
          <Button
            icon="help-circle-outline"
            mode={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === dllGuideIndex
                ? 'contained'
                : 'outlined'
            }
            style={[
              styles.guideButton,
              (isGamepadActive || Platform.isTV) &&
                focusedIndex === dllGuideIndex &&
                styles.tvButtonFocused,
            ]}
            onPress={() => navigation.navigate('LsfgDllGuide')}>
            {t('LsfgDllGuideEntry')}
          </Button>
        </View>
      );
    }
    if (
      currentMetas.name === 'xhome_bitrate_mode' ||
      currentMetas.name === 'xcloud_bitrate_mode' ||
      currentMetas.name === 'audio_bitrate_mode'
    ) {
      const isCustomSliderFocused =
        (isGamepadActive || Platform.isTV) &&
        focusedIndex === customSliderIndex;
      return (
        <>
          <RadioButton.Group onValueChange={val => setValue(val)} value={value}>
            {optionsList.map((item, idx) => renderRadioItem(item, idx))}
          </RadioButton.Group>
          {value === 'custom' && (
            <View
              style={[
                styles.sliderBox,
                isCustomSliderFocused && styles.sliderBoxFocused,
              ]}>
              <Text
                style={[
                  styles.sliderTitle,
                  isCustomSliderFocused && {
                    color: theme.colors.primary,
                    fontWeight: '700',
                  },
                ]}>
                {t('Current')}: {value2} Mbps
              </Text>
              <Slider
                style={styles.slider}
                value={value2}
                minimumValue={1}
                maximumValue={50}
                step={1}
                lowerLimit={1}
                onValueChange={val => {
                  setValue2(val);
                }}
                minimumTrackTintColor={primaryColor}
                maximumTrackTintColor="grey"
              />
            </View>
          )}
        </>
      );
    }
    if (
      currentMetas.name === 'signaling_home' ||
      currentMetas.name === 'signaling_cloud'
    ) {
      return (
        <RadioButton.Group onValueChange={val => setValue(val)} value={value}>
          {optionsList.map((item, idx) => renderRadioItem(item, idx))}
        </RadioButton.Group>
      );
    }
    if (currentMetas.type === 'radio') {
      return (
        <RadioButton.Group onValueChange={val => setValue(val)} value={value}>
          {optionsList.map((item, idx) => renderRadioItem(item, idx))}
        </RadioButton.Group>
      );
    } else if (currentMetas.type === 'color') {
      const selectedColor = normalizeHexColor(
        value,
        DEFAULT_THEME_PRIMARY_COLOR,
      );

      return (
        <View style={styles.colorWrap}>
          <Text style={styles.sliderTitle}>
            {t('Current')}: {selectedColor}
          </Text>
          <View style={styles.currentColorRow}>
            <View
              style={[
                styles.currentColorPreview,
                {
                  backgroundColor: selectedColor,
                },
              ]}
            />
          </View>
          <RadioButton.Group
            onValueChange={val =>
              setValue(normalizeHexColor(val, DEFAULT_THEME_PRIMARY_COLOR))
            }
            value={selectedColor}>
            {optionsList.map((item, idx) =>
              renderRadioItem(
                {
                  label: item.label,
                  value: item.value,
                  color: item.value,
                  uncheckedColor: item.value,
                },
                idx,
              ),
            )}
          </RadioButton.Group>
        </View>
      );
    } else if (currentMetas.type === 'slider') {
      const isNormalSliderFocused =
        (isGamepadActive || Platform.isTV) && focusedIndex === 0;
      return (
        <View
          style={[
            styles.sliderBox,
            isNormalSliderFocused && styles.sliderBoxFocused,
          ]}>
          <Text
            style={[
              styles.sliderTitle,
              isNormalSliderFocused && {
                color: theme.colors.primary,
                fontWeight: '700',
              },
            ]}>
            {t('Current')}: {value}
          </Text>
          <Slider
            style={styles.slider}
            value={value}
            minimumValue={currentMetas.min}
            maximumValue={currentMetas.max}
            step={currentMetas.step}
            onValueChange={val => {
              setValue(parseFloat(val.toFixed(2)));
            }}
            lowerLimit={currentMetas.min}
            minimumTrackTintColor={primaryColor}
            maximumTrackTintColor="grey"
          />
        </View>
      );
    } else {
      return null;
    }
  };

  return (
    <View
      style={styles.container}
      onTouchStart={() => {
        if (!Platform.isTV) setIsGamepadActive(false);
      }}>
      <ScrollView
        ref={scrollViewRef}
        style={hasDllGuide ? styles.dllScroll : styles.scrollView}
        contentContainerStyle={
          isGamepadActive || Platform.isTV ? {paddingBottom: 64} : undefined
        }>
        <Card style={heroCardStyle}>
          <Card.Content>
            <Text style={heroDescStyle}>{currentMetas?.description || ''}</Text>
            {!!currentMetas?.tips && (
              <Text style={heroHintStyle}>{currentMetas.tips}</Text>
            )}
          </Card.Content>
        </Card>

        <Divider />

        {renderOptions()}
      </ScrollView>

      <Footer {...(hasDllGuide ? {style: styles.dllFooter} : {})}>
        <View style={hasDllGuide ? styles.dllActions : styles.buttonWrap}>
          <Button
            mode={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === saveButtonIndex
                ? 'contained'
                : 'elevated'
            }
            buttonColor={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === saveButtonIndex
                ? theme.colors.primary
                : undefined
            }
            textColor={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === saveButtonIndex
                ? '#FFFFFF'
                : undefined
            }
            style={[
              styles.button,
              (isGamepadActive || Platform.isTV) &&
                focusedIndex === saveButtonIndex &&
                styles.tvButtonFocused,
            ]}
            loading={currentMetas?.type === 'action' && isImportingDll}
            disabled={currentMetas?.type === 'action' && isImportingDll}
            onPress={handleSave}>
            {currentMetas?.type === 'action'
              ? isImportingDll
                ? t('LosslessDllImporting')
                : t('ImportLsfgFile', {file: importFile})
              : t('Save')}
          </Button>
          <Button
            mode={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === backButtonIndex
                ? 'contained'
                : 'text'
            }
            buttonColor={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === backButtonIndex
                ? theme.colors.primary
                : undefined
            }
            textColor={
              (isGamepadActive || Platform.isTV) &&
              focusedIndex === backButtonIndex
                ? '#FFFFFF'
                : undefined
            }
            style={[
              styles.button,
              (isGamepadActive || Platform.isTV) &&
                focusedIndex === backButtonIndex &&
                styles.tvButtonFocused,
            ]}
            onPress={() => navigation.goBack()}>
            {t('Back')}
          </Button>
        </View>

        <GamepadFooterHints
          visible={showHints}
          inline={hasDllGuide}
          hints={[
            {button: 'A', label: t('Select')},
            {button: 'B', label: t('Back')},
          ]}
        />
      </Footer>
    </View>
  );
}

const styles = StyleSheet.create({
  container: {
    flex: 1,
  },
  heroCard: {
    margin: 12,
    backgroundColor: '#16351c',
  },
  heroDesc: {
    color: '#C0D8BF',
    lineHeight: 20,
  },
  heroHint: {
    color: '#a5c6a3',
    marginTop: 8,
    lineHeight: 18,
  },
  scrollView: {
    marginBottom: 120,
  },
  sliderTitle: {
    padding: 10,
  },
  actionStatus: {
    paddingHorizontal: 20,
    paddingTop: 12,
    paddingBottom: 8,
  },
  dllScroll: {
    flex: 1,
  },
  dllFooter: {
    flexDirection: 'row',
    alignItems: 'center',
    paddingHorizontal: 16,
    paddingBottom: 16,
    gap: 12,
  },
  dllActions: {
    flex: 1,
  },
  guideButton: {
    marginHorizontal: 16,
    marginBottom: 12,
  },
  slider: {
    width: '100%',
    height: 40,
  },
  colorWrap: {
    paddingHorizontal: 10,
    paddingBottom: 16,
  },
  currentColorRow: {
    marginBottom: 14,
  },
  currentColorPreview: {
    width: 64,
    height: 28,
    borderRadius: 8,
    borderWidth: 1,
    borderColor: '#666',
  },
  buttonWrap: {
    position: 'absolute',
    left: 0,
    width: '100%',
    bottom: 20,
    paddingLeft: 10,
    paddingRight: 10,
  },
  button: {
    marginTop: 10,
    transform: [{scale: 1}],
  },
  optionItemWrap: {
    marginHorizontal: 8,
    marginVertical: 2,
    borderRadius: 8,
  },
  optionItemFocused: {
    borderWidth: 2,
    borderColor: '#FFFFFF',
    backgroundColor: 'rgba(255, 255, 255, 0.12)',
    elevation: 4,
  },
  sliderBox: {
    marginHorizontal: 8,
    padding: 8,
    borderRadius: 8,
  },
  sliderBoxFocused: {
    borderWidth: 2,
    borderColor: '#FFFFFF',
    backgroundColor: 'rgba(255, 255, 255, 0.12)',
    elevation: 4,
  },
  tvButtonFocused: {
    borderWidth: 2.5,
    borderColor: '#FFFFFF',
    transform: [{scale: 1.03}],
    elevation: 8,
  },
});

export default SettingDetailScreen;

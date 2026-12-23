import React from 'react';
import {
  Alert,
  NativeModules,
  Platform,
  ScrollView,
  StyleSheet,
  ToastAndroid,
  View,
} from 'react-native';
import {useTranslation} from 'react-i18next';
import {useSelector} from 'react-redux';
import CookieManager from '@react-native-cookies/cookies';
import RNRestart from 'react-native-restart';
import Spinner from '../components/Spinner';
import SettingItem from '../components/SettingItem';
import GamepadFooterHints from '../components/GamepadFooterHints';
import {
  useGamepadActiveState,
  useGamepadNavigation,
} from '../utils/useGamepadNavigation';
import {getSettings, resetSettings} from '../store/settingStore';
import {clearStreamToken} from '../store/streamTokenStore';
import {clearWebToken} from '../store/webTokenStore';
import {clearXcloudData} from '../store/xcloudStore';
import {clearConsolesData} from '../store/consolesStore';
import {clearServerData} from '../store/serverStore';
import {storage} from '../store/mmkv';
import bases from '../common/settings/bases';
import display from '../common/settings/display';
import {useFocusEffect} from '@react-navigation/native';
import {frameGenSettings} from '../common/settings/framegen';
import {frameGenProfile} from '../common/frameGenControls';
import {normalizeFrameGenBackend} from '../common/frameGenBackend';
import {readModelFiles} from '../common/lsfgHints';
import gamepad from '../common/settings/gamepad';
import vgamepad from '../common/settings/vgamepad';
import audio from '../common/settings/audio';
import xcloud from '../common/settings/xcloud';
import xhome from '../common/settings/xhome';
import sensor from '../common/settings/sensor';
import server from '../common/settings/server';
import others from '../common/settings/others';
import {getSettingsGroup, SettingsGroupId} from '../common/settings/groups';

const {UsbRumbleManager} = NativeModules;

type GroupEntry = {
  id: string;
  title: string;
  description?: string;
  onPress: () => void | Promise<void>;
};

function SettingsGroupScreen({navigation, route}) {
  const {t, i18n} = useTranslation();
  const authentication = useSelector((state: any) => state.authentication);
  const [loading, setLoading] = React.useState(false);
  const [isGamepadActive, setIsGamepadActive] = useGamepadActiveState();
  const [focusedIndex, setFocusedIndex] = React.useState(0);
  const scrollViewRef = React.useRef<ScrollView>(null);
  const itemLayouts = React.useRef<Record<number, {y: number; height: number}>>(
    {},
  );
  const scrollViewHeight = React.useRef(0);
  const groupId = route.params?.group as SettingsGroupId | undefined;
  const group = getSettingsGroup(groupId);
  const [generation, setGeneration] = React.useState(() => {
    const settings = getSettings();
    const backend = normalizeFrameGenBackend(settings.framegen_backend);
    return {backend, profile: frameGenProfile(backend, settings.framegen_model)};
  });
  useFocusEffect(React.useCallback(() => {
    if (groupId !== 'framegen') return;
    let active = true;
    const settings = getSettings();
    const backend = normalizeFrameGenBackend(settings.framegen_backend);
    const model = settings.framegen_model;
    const update = (profile: typeof generation.profile) => {
      if (active) setGeneration({backend, profile});
    };
    if (backend === 'lsfg' && model === 1) {
      readModelFiles().then(files => update(frameGenProfile(backend, model, files)));
    } else {
      update(frameGenProfile(backend, model));
    }
    return () => { active = false; };
  }, [groupId]));
  const currentLanguage = i18n.language;

  const sisuToken = authentication._tokenStore.getSisuToken();
  const userToken = authentication._tokenStore.getUserToken();
  let isAuthed = !!userToken?.data?.access_token;
  let user = '';
  if (sisuToken?.data?.AuthorizationToken) {
    isAuthed = true;
    user = sisuToken.data.AuthorizationToken.DisplayClaims?.xui?.[0]?.mgt || '';
  }

  const openSetting = React.useCallback(
    async (id: string) => {
      if (id === 'maping') {
        const settings = getSettings();
        const hasValidUsbDevice = await UsbRumbleManager.getHasValidUsbDevice();
        if (settings.bind_usb_device && hasValidUsbDevice) {
          Alert.alert(
            t(
              'After replacing the Android controller driver, controller button mapping is temporarily not supported',
            ),
          );
          return;
        }
        navigation.navigate(
          settings.gamepad_kernal === 'Web' ? 'GameMap' : 'NativeGameMap',
        );
        return;
      }
      navigation.navigate('SettingDetail', groupId === 'framegen'
        ? {id, frameGenProfile: generation.profile} : {id});
    },
    [navigation, t, groupId, generation.profile],
  );

  const clearCache = React.useCallback(() => {
    clearXcloudData();
    clearConsolesData();
    clearServerData();
    resetSettings();
    ToastAndroid.show(t('Success'), ToastAndroid.SHORT);
    setTimeout(() => RNRestart.restart(), 1000);
  }, [t]);

  const logout = React.useCallback(() => {
    Alert.alert(t('Warning'), t('Do you want to logout?'), [
      {text: t('Cancel'), style: 'cancel'},
      {
        text: t('Confirm'),
        style: 'default',
        onPress: () => {
          setLoading(true);
          clearStreamToken();
          clearWebToken();
          clearXcloudData();
          clearConsolesData();
          clearServerData();
          authentication._tokenStore.clear();
          CookieManager.clearAll();
          try {
            storage.delete('user.account_tier');
            storage.delete('user.account_tier_owner');
            storage.delete('user.gamertag');
            storage.delete('user.gamerpic');
          } catch {}
          setTimeout(() => RNRestart.restart(), 1000);
        },
      },
    ]);
  }, [authentication._tokenStore, t]);

  const entries = React.useMemo<GroupEntry[]>(() => {
    const fromMetadata = (items: any[]) =>
      items.map(item => ({
        id: item.name,
        title: item.title,
        description: item.description,
        onPress: () => openSetting(item.name),
      }));

    switch (groupId) {
      case 'bases':
        return fromMetadata(bases);
      case 'xcloud':
        return fromMetadata(xcloud);
      case 'display': {
        const visible = display.filter(
          item => !Platform.isTV || item.name !== 'picture_in_picture',
        );
        return [
          ...fromMetadata(visible),
          {
            id: 'display_custom',
            title: t('Display'),
            description: t(
              'Set parameters such as screen clarity and saturation',
            ),
            onPress: () => {
              const settings = getSettings();
              if (
                settings.render_engine === 'native' ||
                settings.render_engine === 'nano'
              ) {
                Alert.alert(
                  t('Display settings is not working in native render engine.'),
                );
                return;
              }
              navigation.navigate('Display');
            },
          },
        ];
      }
      case 'framegen':
        return fromMetadata(frameGenSettings(generation.profile, generation.backend, t));
      case 'gamepad':
        return [
          ...fromMetadata(gamepad),
          {
            id: 'gamepad_test',
            title: t('GamepadTestTitle'),
            description: t('GamepadTestDescription'),
            onPress: () => navigation.navigate('GamepadTest'),
          },
        ];
      case 'vgamepad':
        return [
          ...fromMetadata(vgamepad),
          {
            id: 'vgamepad_custom',
            title: t('Customize virtual buttons'),
            description: t('Customize buttons of virtual gamepad'),
            onPress: () => navigation.navigate('VirtualGamepadSettings'),
          },
          {
            id: 'vgamepad_hold',
            title: t('Auto toggle hold buttons'),
            description: t('Select what buttons become toggle holdable'),
            onPress: () => navigation.navigate('HoldButtons'),
          },
          {
            id: 'vgamepad_macro',
            title: t('Virtual macro settings'),
            description: t('Enable macro button and edit its action sequence'),
            onPress: () => navigation.navigate('VirtualMacroSettings'),
          },
        ];
      case 'audio':
        return fromMetadata(audio);
      case 'xhome':
        return fromMetadata(xhome);
      case 'sensor':
        return fromMetadata(sensor);
      case 'dualsense':
        return [
          {
            id: 'ds5_left',
            title: t('DualSense_adaptive_trigger_left'),
            description: t('DualSense_adaptive_trigger_left_desc'),
            onPress: () => navigation.navigate('Ds5', {type: 'left'}),
          },
          {
            id: 'ds5_right',
            title: t('DualSense_adaptive_trigger_right'),
            description: t('DualSense_adaptive_trigger_right_desc'),
            onPress: () => navigation.navigate('Ds5', {type: 'right'}),
          },
        ];
      case 'server':
        return [
          ...fromMetadata(server),
          {
            id: 'turn_server',
            title: t('TURN server'),
            description: t('Custom TURN server'),
            onPress: () => navigation.navigate('Server'),
          },
        ];
      case 'others': {
        const result: GroupEntry[] = [
          ...fromMetadata(others),
          {
            id: 'clear_cache',
            title: t('Clear Cache'),
            description: t('Clear XStreaming Cache Data(Keep login data)'),
            onPress: clearCache,
          },
          {
            id: 'transfer',
            title: t('ConfigTransfer'),
            description: t('ConfigTransferDescription'),
            onPress: () => navigation.navigate('Transfer'),
          },
          {
            id: 'device_infos',
            title: t('Device testing'),
            description: t('Testing current device and controller'),
            onPress: () => navigation.navigate('DeviceInfos'),
          },
          {
            id: 'about',
            title: t('About'),
            description: t('About XStreaming'),
            onPress: () =>
              navigation.navigate(
                currentLanguage === 'zh' || currentLanguage === 'zht'
                  ? 'AboutZh'
                  : 'About',
              ),
          },
        ];
        if (currentLanguage === 'zh' || currentLanguage === 'zht') {
          result.push({
            id: 'feedback',
            title: '支持及交流',
            description: '支持开发或交流使用心得',
            onPress: () => navigation.navigate('Feedback'),
          });
        }
        if (__DEV__) {
          result.push({
            id: 'debug',
            title: 'DEBUG',
            description: 'Enter debug',
            onPress: () => navigation.navigate('Debug'),
          });
        }
        result.push(
          {
            id: 'history',
            title: t('HistoryTitle'),
            description: t('HistoryDesc'),
            onPress: () => navigation.navigate('History'),
          },
          {
            id: 'thanks',
            title: t('Thanks'),
            onPress: () => navigation.navigate('Thanks'),
          },
        );
        if (isAuthed) {
          result.push({
            id: 'logout',
            title: t('Logout'),
            description: user ? `${t('Current user')}: ${user}` : undefined,
            onPress: logout,
          });
        }
        return result;
      }
      default:
        return [];
    }
  }, [
    clearCache,
    currentLanguage,
    generation,
    groupId,
    isAuthed,
    logout,
    navigation,
    openSetting,
    t,
    user,
  ]);

  React.useEffect(() => {
    navigation.setOptions({title: group ? t(group.titleKey) : t('Settings')});
  }, [group, navigation, t]);

  React.useEffect(() => {
    setFocusedIndex(prev => Math.max(0, Math.min(prev, entries.length - 1)));
  }, [entries.length]);

  useGamepadNavigation({
    onUp: () => setFocusedIndex(prev => Math.max(0, prev - 1)),
    onDown: () =>
      setFocusedIndex(prev => Math.min(entries.length - 1, prev + 1)),
    onSelect: () => entries[focusedIndex]?.onPress(),
    onBack: () => navigation.goBack(),
  });

  const scrollToFocused = React.useCallback((index: number) => {
    const layout = itemLayouts.current[index];
    if (layout && scrollViewRef.current) {
      const viewHeight = scrollViewHeight.current || 600;
      scrollViewRef.current.scrollTo({
        y: Math.max(0, layout.y - (viewHeight - layout.height) / 2),
        animated: true,
      });
    }
  }, []);

  React.useEffect(() => {
    if (isGamepadActive || Platform.isTV) {
      scrollToFocused(focusedIndex);
    }
  }, [focusedIndex, isGamepadActive, scrollToFocused]);

  return (
    <View
      style={styles.container}
      onTouchStart={() => {
        if (!Platform.isTV) {
          setIsGamepadActive(false);
        }
      }}>
      <Spinner loading={loading} text={t('Loading...')} />
      <ScrollView
        ref={scrollViewRef}
        removeClippedSubviews={false}
        onLayout={event => {
          scrollViewHeight.current = event.nativeEvent.layout.height;
        }}
        contentContainerStyle={[
          styles.content,
          (isGamepadActive || Platform.isTV) && styles.contentWithHints,
        ]}>
        {entries.map((entry, index) => (
          <View
            key={entry.id}
            onLayout={event => {
              itemLayouts.current[index] = event.nativeEvent.layout;
            }}>
            <SettingItem
              title={entry.title}
              description={entry.description}
              isFocused={
                (isGamepadActive || Platform.isTV) && focusedIndex === index
              }
              onFocus={() => {
                setIsGamepadActive(true);
                setFocusedIndex(index);
              }}
              onPress={entry.onPress}
            />
          </View>
        ))}
      </ScrollView>

      <GamepadFooterHints
        visible={isGamepadActive || Platform.isTV}
        hints={[
          {button: 'DPAD', label: t('Navigate')},
          {button: 'A', label: t('Select')},
          {button: 'B', label: t('Back')},
        ]}
      />
    </View>
  );
}

const styles = StyleSheet.create({
  container: {
    flex: 1,
  },
  content: {
    paddingTop: 10,
    paddingBottom: 28,
  },
  contentWithHints: {
    paddingBottom: 150,
  },
});

export default SettingsGroupScreen;

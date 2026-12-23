import React from 'react';
import {
  Alert,
  NativeModules,
  Platform,
  Pressable,
  ScrollView,
  StyleSheet,
  ToastAndroid,
  View,
} from 'react-native';
import {Button, Icon, Text, useTheme} from 'react-native-paper';
import {useFocusEffect, useIsFocused} from '@react-navigation/native';
import {useTranslation} from 'react-i18next';
import {
  missingFile,
  type Backend31,
  type ModelFiles,
} from '../common/lsfgFiles';
import {readModelFiles} from '../common/lsfgHints';
import GamepadFooterHints from '../components/GamepadFooterHints';
import {getSettings, saveSettings} from '../store/settingStore';
import {
  useGamepadActiveState,
  useGamepadNavigation,
} from '../utils/useGamepadNavigation';

const {FrameGenAssetModule} = NativeModules;

export default function LsfgSettings({
  navigation,
  manageFiles,
}: {
  navigation: any;
  manageFiles: boolean;
}) {
  const {t} = useTranslation();
  const {colors} = useTheme();
  const [files, setFiles] = React.useState<ModelFiles>();
  const [legacy, setLegacy] = React.useState(
    () => getSettings().framegen_model === 1,
  );
  const [choice, setChoice] = React.useState<Backend31>();
  const [expanded, setExpanded] = React.useState(false);
  const [busy, setBusy] = React.useState(false);
  const [focus, setFocus] = React.useState(0);
  const [pad, setPad] = useGamepadActiveState();
  const focused = useIsFocused();
  const showPad = pad || Platform.isTV;
  const scroll = React.useRef<ScrollView>(null);
  const offsets = React.useRef<number[]>([]);
  const preference = choice ?? files?.preference ?? 'AUTO';

  React.useLayoutEffect(() => {
    navigation.setOptions({
      title: t(manageFiles ? 'ImportLosslessDll' : 'LsfgModel'),
    });
  }, [navigation, manageFiles, t]);

  useFocusEffect(
    React.useCallback(() => {
      let active = true;
      readModelFiles().then(result => {
        if (active) setFiles(result);
      });
      return () => {
        active = false;
      };
    }, []),
  );

  const pick = async () => {
    if (busy) return;
    if (!FrameGenAssetModule?.importLosslessDll) {
      Alert.alert(t('Warning'), t('LosslessDllImportUnavailable'));
      return;
    }
    setBusy(true);
    try {
      const file = await FrameGenAssetModule.importLosslessDll();
      setFiles(await readModelFiles());
      ToastAndroid.show(
        t('LosslessDllImportSuccess', {file}),
        ToastAndroid.SHORT,
      );
    } catch (error: any) {
      if (error?.code !== 'USER_CANCEL') {
        Alert.alert(
          t('Warning'),
          error?.code === 'INCOMPATIBLE_LSFG_FILE'
            ? t('LosslessDllIncompatible')
            : t('LosslessDllImportFailed') + ' ' + (error?.message ?? ''),
        );
      }
    } finally {
      setBusy(false);
    }
  };

  const save = async () => {
    if (busy) return;
    const file = missingFile(files, legacy, preference);
    if (file) {
      Alert.alert(t('LsfgFileRequiredTitle'), t('LsfgFileRequired', {file}), [
        {text: t('Cancel'), style: 'cancel'},
        {
          text: t('GoToImport'),
          onPress: () =>
            navigation.push('SettingDetail', {
              id: 'smart_frame_generation_dll',
            }),
        },
      ]);
      return;
    }
    setBusy(true);
    try {
      if (legacy && preference !== files?.preference) {
        await FrameGenAssetModule.setBackend31(preference);
      }
      saveSettings({...getSettings(), framegen_model: legacy ? 1 : 0});
      ToastAndroid.show(t('Saved'), ToastAndroid.SHORT);
      navigation.goBack();
    } catch (error: any) {
      Alert.alert(t('Warning'), String(error?.message ?? error));
    } finally {
      setBusy(false);
    }
  };

  const back = () => navigation.goBack();
  const guide = () => navigation.navigate('LsfgDllGuide');
  const toggle = () => setExpanded(v => !v);
  const backends: Backend31[] = ['AUTO', 'VULKAN', 'CLASSIC'];
  const names = {AUTO: t('Auto'), VULKAN: 'Vulkan', CLASSIC: 'Classic'};
  const actions: Array<() => void> = manageFiles
    ? [pick, pick, guide]
    : [() => setLegacy(false), () => setLegacy(true)];
  if (!manageFiles && legacy) {
    actions.push(toggle);
    if (expanded) backends.forEach(key => actions.push(() => setChoice(key)));
  }
  const primary = actions.length;
  actions.push(manageFiles ? pick : save, back);
  const last = actions.length - 1;
  const current = Math.min(focus, last);
  useGamepadNavigation({
    enabled: focused && !busy,
    onUp: () => setFocus(Math.max(0, current - 1)),
    onDown: () => setFocus(Math.min(last, current + 1)),
    onSelect: actions[current],
    onBack: back,
  });
  React.useEffect(() => {
    if (!showPad || current >= primary) return;
    const top = offsets.current[current] ?? 0;
    scroll.current?.scrollTo({y: Math.max(0, top - 68), animated: true});
  }, [current, showPad, primary]);

  const highlight = (index: number) =>
    showPad && current === index ? {borderColor: colors.onSurface} : null;
  const row = (
    index: number,
    title: string,
    detail: string,
    selected: boolean,
    kind: 'file' | 'radio' | 'expand' = 'radio',
  ) => {
    const radio = kind === 'radio';
    const accent = selected ? colors.primary : colors.onSurfaceVariant;
    const icon =
      kind === 'file'
        ? selected
          ? 'check-circle'
          : 'file-outline'
        : kind === 'expand'
        ? 'tune-variant'
        : selected
        ? 'radiobox-marked'
        : 'radiobox-blank';
    return (
      <Pressable
        key={index}
        accessibilityRole={radio ? 'radio' : 'button'}
        accessibilityState={
          radio ? {checked: selected} : kind === 'expand' ? {expanded} : {}
        }
        onLayout={e => {
          offsets.current[index] = e.nativeEvent.layout.y;
        }}
        onPress={actions[index]}
        disabled={busy}
        style={({pressed}) => [
          styles.row,
          {
            backgroundColor: colors.elevation.level2,
            borderColor: radio && selected ? colors.primary : 'transparent',
            opacity: pressed ? 0.7 : 1,
          },
          highlight(index),
        ]}>
        <Icon source={icon} size={22} color={accent} />
        <View style={styles.copy}>
          <Text variant="titleMedium">{title}</Text>
          <Text variant="bodyMedium" style={{color: colors.onSurfaceVariant}}>
            {detail}
          </Text>
        </View>
        {kind === 'file' && (
          <Text
            variant="labelMedium"
            style={[styles.link, {color: colors.primary}]}>
            {t(selected ? 'LsfgReimport' : 'GoToImport')}
          </Text>
        )}
        {kind === 'expand' && (
          <Icon source={expanded ? 'chevron-up' : 'chevron-down'} size={22} />
        )}
      </Pressable>
    );
  };

  return (
    <View
      style={styles.screen}
      onTouchStart={() => {
        if (!Platform.isTV) setPad(false);
      }}>
      <ScrollView ref={scroll} contentContainerStyle={styles.list}>
        {manageFiles ? (
          <>
            <Text variant="bodyMedium" style={styles.help}>
              {t('LosslessDllImportDesc')}
            </Text>
            {row(
              0,
              'Lossless.dll',
              files?.classic ? 'LSFG 4.0  ·  3.1 Classic' : 'LSFG 4.0',
              !!files?.steam,
              'file',
            )}
            {row(
              1,
              'lsfg-vk.dll',
              'LSFG 3.1 Vulkan',
              !!files?.dedicated,
              'file',
            )}
            <Text
              variant="bodySmall"
              style={[styles.help, {color: colors.onSurfaceVariant}]}>
              {t('LsfgImportTargetHelp')}
            </Text>
            <Button
              icon="help-circle-outline"
              mode="outlined"
              onLayout={e => {
                offsets.current[2] = e.nativeEvent.layout.y;
              }}
              style={highlight(2)}
              onPress={guide}>
              {t('LsfgDllGuideEntry')}
            </Button>
          </>
        ) : (
          <>
            {row(0, 'LSFG 4.0', t('LsfgQualityModel'), !legacy)}
            {row(1, 'LSFG 3.1', t('LsfgCompatModel'), legacy)}
            {legacy &&
              row(
                2,
                t('LsfgAdvanced'),
                t('Lsfg31Backend') + ' · ' + names[preference],
                false,
                'expand',
              )}
            {legacy && expanded && (
              <>
                <Text variant="titleSmall" style={styles.help}>
                  {t('Lsfg31Backend')}
                </Text>
                {backends.map((key, i) => {
                  const missing = missingFile(files, true, key);
                  const detail =
                    key === 'AUTO'
                      ? t('LsfgAutoHelp')
                      : (key === 'CLASSIC'
                          ? 'Lossless.dll · FP32'
                          : 'lsfg-vk.dll') +
                        (missing ? ' · ' + t('LsfgFileNotImported') : '');
                  return row(
                    i + 3,
                    names[key] + (i === 0 ? ' · ' + t('LsfgRecommended') : ''),
                    detail,
                    preference === key,
                  );
                })}
              </>
            )}
          </>
        )}
      </ScrollView>
      <View style={styles.footer}>
        <View style={styles.buttons}>
          <Button
            mode="contained"
            icon={manageFiles ? 'plus' : undefined}
            loading={busy}
            disabled={busy}
            style={[styles.button, highlight(primary)]}
            onPress={actions[primary]}>
            {t(manageFiles ? 'ImportLsfgFile' : 'Save')}
          </Button>
          <Button style={[styles.button, highlight(last)]} onPress={back}>
            {t('Back')}
          </Button>
        </View>
        <GamepadFooterHints
          inline
          visible={showPad}
          hints={[
            {button: 'A', label: t('Select')},
            {button: 'B', label: t('Back')},
          ]}
        />
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  screen: {flex: 1},
  list: {padding: 16, gap: 12},
  help: {paddingHorizontal: 4, lineHeight: 21},
  row: {
    flexDirection: 'row',
    alignItems: 'center',
    padding: 14,
    gap: 12,
    borderWidth: 1.5,
    borderRadius: 16,
    minHeight: 76,
  },
  copy: {flex: 1, gap: 3},
  link: {maxWidth: '32%', textAlign: 'right'},
  footer: {flexDirection: 'row', alignItems: 'center', padding: 16, gap: 12},
  buttons: {flex: 1, gap: 6},
  button: {borderWidth: 1.5, borderColor: 'transparent'},
});

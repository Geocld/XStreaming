import React from 'react';
import {
  Platform,
  Pressable,
  ScrollView,
  StyleSheet,
  useWindowDimensions,
  View,
} from 'react-native';
import {Icon, Text, useTheme} from 'react-native-paper';
import {useTranslation} from 'react-i18next';
import {
  useGamepadActiveState,
  useGamepadNavigation,
} from '../utils/useGamepadNavigation';
import GamepadFooterHints from '../components/GamepadFooterHints';
import {SETTINGS_GROUPS} from '../common/settings/groups';
import {debugFactory} from '../utils/debug';

import pkg from '../../package.json';

const log = debugFactory('SettingsScreen');

function SettingsScreen({navigation}) {
  const {t} = useTranslation();
  const theme = useTheme();
  const {width} = useWindowDimensions();
  const [isGamepadActive, setIsGamepadActive] = useGamepadActiveState();
  const [focusedIndex, setFocusedIndex] = React.useState(0);
  const scrollViewRef = React.useRef<ScrollView>(null);
  const itemLayouts = React.useRef<Record<number, {y: number; height: number}>>(
    {},
  );
  const scrollViewHeight = React.useRef(0);
  const columns = width >= 700 ? 2 : 1;

  const openGroup = React.useCallback(
    (index: number) => {
      const group = SETTINGS_GROUPS[index];
      if (group) {
        navigation.navigate('SettingsGroup', {group: group.id});
      }
    },
    [navigation],
  );

  useGamepadNavigation({
    onUp: () => {
      setFocusedIndex(prev => Math.max(0, prev - columns));
    },
    onDown: () => {
      setFocusedIndex(prev =>
        Math.min(SETTINGS_GROUPS.length - 1, prev + columns),
      );
    },
    onLeft: () => {
      setFocusedIndex(prev => (prev % columns > 0 ? prev - 1 : prev));
    },
    onRight: () => {
      setFocusedIndex(prev =>
        prev % columns < columns - 1 && prev + 1 < SETTINGS_GROUPS.length
          ? prev + 1
          : prev,
      );
    },
    onSelect: () => openGroup(focusedIndex),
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

  React.useEffect(() => {
    log.info('settings page show');
  }, []);

  return (
    <View
      style={styles.container}
      onTouchStart={() => {
        if (!Platform.isTV) {
          setIsGamepadActive(false);
        }
      }}>
      <ScrollView
        ref={scrollViewRef}
        removeClippedSubviews={false}
        onLayout={event => {
          scrollViewHeight.current = event.nativeEvent.layout.height;
        }}
        contentContainerStyle={[
          styles.scrollContent,
          (isGamepadActive || Platform.isTV) && styles.scrollContentWithHints,
        ]}>
        <View style={styles.grid}>
          {SETTINGS_GROUPS.map((group, index) => {
            const isFocused =
              (isGamepadActive || Platform.isTV) && focusedIndex === index;
            const title = t(group.titleKey);
            const summary = group.summaryKeys.map(key => t(key)).join(' · ');

            return (
              <View
                key={group.id}
                style={columns === 2 ? styles.cardCellWide : styles.cardCell}
                onLayout={event => {
                  itemLayouts.current[index] = event.nativeEvent.layout;
                }}>
                <Pressable
                  accessible
                  accessibilityRole="button"
                  accessibilityLabel={title}
                  accessibilityHint={summary}
                  accessibilityState={{selected: isFocused}}
                  focusable
                  onFocus={() => {
                    setIsGamepadActive(true);
                    setFocusedIndex(index);
                  }}
                  onPress={() => openGroup(index)}
                  style={({pressed}) => [
                    styles.card,
                    {
                      backgroundColor: theme.dark
                        ? 'rgba(255, 255, 255, 0.06)'
                        : theme.colors.surface,
                      borderColor: isFocused
                        ? theme.colors.primary
                        : theme.dark
                        ? 'rgba(255, 255, 255, 0.1)'
                        : 'rgba(0, 0, 0, 0.08)',
                    },
                    isFocused && styles.cardFocused,
                    pressed && styles.cardPressed,
                  ]}>
                  <View
                    style={[
                      styles.iconContainer,
                      {backgroundColor: theme.colors.primaryContainer},
                    ]}>
                    <Icon
                      source={group.icon}
                      size={28}
                      color={theme.colors.onPrimaryContainer}
                    />
                  </View>
                  <View style={styles.cardContent}>
                    <Text
                      variant="titleMedium"
                      numberOfLines={1}
                      style={[
                        styles.cardTitle,
                        isFocused && {color: theme.colors.primary},
                      ]}>
                      {title}
                    </Text>
                    <Text
                      variant="bodyMedium"
                      numberOfLines={2}
                      style={[
                        styles.cardSummary,
                        {color: theme.colors.onSurfaceVariant},
                      ]}>
                      {summary}
                    </Text>
                  </View>
                  <Icon
                    source="chevron-right"
                    size={24}
                    color={
                      isFocused
                        ? theme.colors.primary
                        : theme.colors.onSurfaceVariant
                    }
                  />
                </Pressable>
              </View>
            );
          })}
        </View>

        <View style={styles.version}>
          <Text style={styles.versionText} variant="titleMedium">
            {t('Version')}: v{pkg.version}
          </Text>
          <Text style={styles.versionText} variant="titleSmall">
            © 2024-{new Date().getFullYear()} Geocld
          </Text>
        </View>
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
  scrollContent: {
    padding: 16,
    paddingBottom: 32,
  },
  scrollContentWithHints: {
    paddingBottom: 150,
  },
  grid: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: 12,
  },
  cardCell: {
    width: '100%',
  },
  cardCellWide: {
    width: '49%',
  },
  card: {
    minHeight: 112,
    borderRadius: 18,
    borderWidth: 2,
    paddingHorizontal: 18,
    paddingVertical: 16,
    flexDirection: 'row',
    alignItems: 'center',
    shadowColor: '#000',
    shadowOffset: {width: 0, height: 4},
    shadowOpacity: 0.12,
    shadowRadius: 10,
    elevation: 3,
  },
  cardFocused: {
    elevation: 8,
    shadowOpacity: 0.28,
    transform: [{scale: 1.015}],
  },
  cardPressed: {
    opacity: 0.82,
    transform: [{scale: 0.99}],
  },
  iconContainer: {
    width: 52,
    height: 52,
    borderRadius: 16,
    alignItems: 'center',
    justifyContent: 'center',
  },
  cardContent: {
    flex: 1,
    paddingHorizontal: 16,
  },
  cardTitle: {
    fontWeight: '700',
    marginBottom: 5,
  },
  cardSummary: {
    lineHeight: 19,
  },
  version: {
    paddingTop: 26,
    paddingBottom: 20,
  },
  versionText: {
    textAlign: 'center',
    paddingTop: 8,
  },
});

export default SettingsScreen;

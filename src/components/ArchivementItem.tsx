import React from 'react';
import {StyleSheet, View} from 'react-native';
import {ProgressBar, Text, useTheme} from 'react-native-paper';
import {useTranslation} from 'react-i18next';
import type {AchievementDetail} from '../web/achievements';
import AchievementImage from './AchievementImage';

function ArchivementItem({item}: {item: AchievementDetail}) {
  const {t} = useTranslation();
  const {colors} = useTheme();
  const {progress, unlocked, unlockedAt, gamerscore} = item;
  const name = item.hidden
    ? t('Secret achievement')
    : item.name ?? t('Unnamed achievement');
  const description = item.hidden
    ? t('Unlock this achievement to reveal its details')
    : item.description;
  const state = unlocked
    ? unlockedAt
      ? t('Achievement unlocked on', {
          date: new Date(unlockedAt).toLocaleDateString(),
        })
      : t('Unlocked')
    : t('Lock');

  return (
    <View
      style={[
        styles.card,
        {
          backgroundColor: unlocked
            ? colors.secondaryContainer
            : colors.elevation.level1,
          borderColor: unlocked ? colors.primary : colors.outlineVariant,
        },
      ]}>
      <View style={styles.image}>
        <AchievementImage
          uris={item.image ? [item.image] : []}
          icon={unlocked ? 'trophy-outline' : 'lock-outline'}
        />
      </View>
      <View style={styles.copy}>
        <Text variant="titleSmall">{name}</Text>
        {description && (
          <Text variant="bodyMedium" style={{color: colors.onSurfaceVariant}}>
            {description}
          </Text>
        )}
        {progress && (
          <View style={styles.objective}>
            <ProgressBar
              progress={progress.current / progress.target}
              style={styles.progress}
              accessibilityLabel={name}
            />
            <Text variant="bodySmall">
              {progress.current.toLocaleString()} /{' '}
              {progress.target.toLocaleString()}
            </Text>
          </View>
        )}
        <View style={styles.meta}>
          <Text
            variant="labelMedium"
            style={{
              color: unlocked ? colors.primary : colors.onSurfaceVariant,
            }}>
            {state}
          </Text>
          {gamerscore !== undefined && (
            <Text variant="labelMedium">{gamerscore.toLocaleString()} G</Text>
          )}
        </View>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  card: {
    flex: 1,
    flexDirection: 'row',
    gap: 12,
    padding: 13,
    marginBottom: 10,
    borderWidth: 1,
    borderRadius: 12,
  },
  image: {height: 49, width: 49, borderRadius: 9, overflow: 'hidden'},
  copy: {flex: 1, gap: 5},
  meta: {flexDirection: 'row', flexWrap: 'wrap', gap: 8},
  objective: {flexDirection: 'row', alignItems: 'center', gap: 8},
  progress: {height: 5, width: 100, borderRadius: 3},
});

export default ArchivementItem;

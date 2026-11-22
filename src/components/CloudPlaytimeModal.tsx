import React from 'react';
import {
  ActivityIndicator,
  Pressable,
  ScrollView,
  StyleSheet,
  Text,
  View,
  useWindowDimensions,
} from 'react-native';
import { Icon, Modal, Portal, useTheme } from 'react-native-paper';
import { useTranslation } from 'react-i18next';
import {
  NormalizedCloudTier,
  ServerCloudPlaytimeSnapshot,
  formatRemainingPlaytimeShort,
} from '../utils/xcloud';
import { useGamepadNavigation } from '../utils/useGamepadNavigation';

export interface CloudPlaytimeModalProps {
  visible: boolean;
  displayTier: NormalizedCloudTier;
  snapshot: ServerCloudPlaytimeSnapshot | null;
  loading: boolean;
  error: string | null;
  onRefresh: () => void;
  onDismiss: () => void;
}

const formatUtcResetDate = (timestampMs: number): string => {
  if (!timestampMs || timestampMs <= 0) {
    return '';
  }
  try {
    return new Date(timestampMs).toLocaleDateString(undefined, {
      timeZone: 'UTC',
      month: 'short',
      day: 'numeric',
    });
  } catch {
    return new Date(timestampMs).toISOString().slice(0, 10);
  }
};

const CloudPlaytimeModal: React.FC<CloudPlaytimeModalProps> = ({
  visible,
  displayTier,
  snapshot,
  loading,
  error,
  onRefresh,
  onDismiss,
}) => {
  const { t } = useTranslation();
  const theme = useTheme();
  const isDark = theme.dark;
  const primary = theme.colors.primary || '#107C10';
  const { width: screenWidth, height: screenHeight } = useWindowDimensions();

  useGamepadNavigation({
    enabled: visible,
    priority: 35,
    onBack: () => {
      onDismiss();
    },
    onSelect: () => {
      onDismiss();
    },
  });

  const colors = React.useMemo(
    () => ({
      cardBg: isDark ? '#141821' : '#FFFFFF',
      cardBorder: isDark ? 'rgba(255,255,255,0.10)' : 'rgba(0,0,0,0.08)',
      subCardBg: isDark ? '#1B202C' : '#F4F6F8',
      subCardBorder: isDark ? 'rgba(255,255,255,0.07)' : 'rgba(0,0,0,0.06)',
      title: isDark ? '#F3F4F6' : '#111827',
      body: isDark ? '#D1D5DB' : '#374151',
      muted: isDark ? '#9CA3AF' : '#6B7280',
      trackBg: isDark ? 'rgba(255,255,255,0.10)' : 'rgba(0,0,0,0.08)',
      divider: isDark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.07)',
      chipBg: isDark ? 'rgba(255,255,255,0.08)' : 'rgba(0,0,0,0.05)',
      chipBorder: isDark ? 'rgba(255,255,255,0.12)' : 'rgba(0,0,0,0.10)',
    }),
    [isDark],
  );

  const tier = snapshot?.tier || displayTier;
  const status = snapshot?.status || 'unknown';
  const isUnlimited = status === 'unlimited';
  const isExhausted = status === 'exhausted';
  const isRemaining = status === 'remaining';
  const isAdSupported = status === 'ad_supported';
  const isLow =
    isRemaining &&
    snapshot !== null &&
    snapshot.totalRemainingSeconds > 0 &&
    snapshot.totalRemainingSeconds <= 3600;

  const statusColor = isExhausted
    ? '#EF4444'
    : isLow
      ? '#F59E0B'
      : isAdSupported
        ? colors.muted
        : primary;

  const hasPeriodic =
    snapshot !== null && snapshot.periodicMaxSeconds > 0 && !isUnlimited;
  const hasPurchased =
    snapshot !== null &&
    (snapshot.purchasedMaxSeconds > 0 ||
      snapshot.purchasedRemainingSeconds > 0) &&
    !isUnlimited;

  const periodicRemainingRatio =
    hasPeriodic && snapshot && snapshot.periodicMaxSeconds > 0
      ? Math.max(
        0,
        Math.min(
          1,
          snapshot.periodicRemainingSeconds / snapshot.periodicMaxSeconds,
        ),
      )
      : 0;

  const resetDateStr = snapshot?.nextResetAtMs
    ? formatUtcResetDate(snapshot.nextResetAtMs)
    : '';

  const modalWidth = Math.min(480, screenWidth - 28);
  const maxCardHeight = Math.max(280, screenHeight - 48);

  const formatRemainingLong = (seconds: number): string => {
    const safe = Math.max(0, Math.floor(seconds));
    if (safe <= 0) {
      return t('{{min}} Minutes', { min: 0 });
    }
    const totalMinutes = Math.ceil(safe / 60);
    const hours = Math.floor(totalMinutes / 60);
    const min = totalMinutes % 60;
    if (hours > 0 && min > 0) {
      return t('{{hours}} Hours {{min}} Minutes', { hours, min });
    }
    if (hours > 0) {
      return t('{{hours}} Hours', { hours });
    }
    return t('{{min}} Minutes', { min });
  };

  return (
    <Portal>
      <Modal
        visible={visible}
        onDismiss={onDismiss}
        contentContainerStyle={[
          styles.modalContainer,
          {
            width: modalWidth,
            maxHeight: maxCardHeight,
            backgroundColor: colors.cardBg,
            borderColor: colors.cardBorder,
          },
        ]}>
        <View style={styles.headerRow}>
          <View style={styles.headerTitleWrap}>
            <Icon source="clock-outline" size={20} color={statusColor} />
            <Text style={[styles.headerTitle, { color: colors.title }]}>
              {t('Cloud Playtime')}
            </Text>
          </View>
          <View style={styles.headerActions}>
            <Pressable
              onPress={onRefresh}
              disabled={loading}
              style={({ pressed }) => [
                styles.iconBtn,
                { opacity: loading || pressed ? 0.5 : 1 },
              ]}>
              {loading ? (
                <ActivityIndicator size="small" color={primary} />
              ) : (
                <Icon source="refresh" size={20} color={colors.muted} />
              )}
            </Pressable>
            <Pressable onPress={onDismiss} style={styles.iconBtn}>
              <Icon source="close" size={20} color={colors.muted} />
            </Pressable>
          </View>
        </View>

        <ScrollView
          showsVerticalScrollIndicator={false}
          contentContainerStyle={styles.scrollContent}>
          <View
            style={[
              styles.sectionCard,
              {
                backgroundColor: colors.subCardBg,
                borderColor: colors.subCardBorder,
              },
            ]}>
            <View style={styles.summaryTopRow}>
              <View style={styles.tierTagRow}>
                <View
                  style={[styles.tierDot, { backgroundColor: statusColor }]}
                />
                <Text style={[styles.tierNameText, { color: colors.title }]}>
                  {tier}
                </Text>
              </View>
              {resetDateStr && !isUnlimited && !isAdSupported ? (
                <Text style={[styles.resetText, { color: colors.muted }]}>
                  {t('Resets on {{date}}', { date: resetDateStr })}
                </Text>
              ) : isAdSupported ? (
                <Text style={[styles.resetText, { color: colors.muted }]}>
                  {t('30 min / session')}
                </Text>
              ) : null}
            </View>

            {loading && !snapshot ? (
              <View style={styles.loadingWrap}>
                <ActivityIndicator size="small" color={primary} />
                <Text style={[styles.stateText, { color: colors.muted }]}>
                  {t('Loading...')}
                </Text>
              </View>
            ) : error && !snapshot ? (
              <View style={styles.errorWrap}>
                <Text style={styles.errorText}>{error}</Text>
                <Pressable
                  onPress={onRefresh}
                  style={({ pressed }) => [
                    styles.retryBtn,
                    {
                      backgroundColor: colors.chipBg,
                      borderColor: colors.chipBorder,
                      opacity: pressed ? 0.7 : 1,
                    },
                  ]}>
                  <Text style={[styles.retryBtnText, { color: colors.title }]}>
                    {t('Refresh')}
                  </Text>
                </Pressable>
              </View>
            ) : isUnlimited ? (
              <View style={styles.unlimitedWrap}>
                <Text style={[styles.bigValueText, { color: primary }]}>
                  {t('Unlimited')}
                </Text>
                <Text style={[styles.descText, { color: colors.muted }]}>
                  {t(
                    'Your Xbox account currently has unlimited ad-free cloud playtime.',
                  )}
                </Text>
              </View>
            ) : isRemaining || isExhausted ? (
              <>
                <View style={styles.quotaNumbersRow}>
                  <View style={styles.quotaLeftStat}>
                    <Text style={[styles.metricLabel, { color: colors.muted }]}>
                      {t('Remaining')}
                    </Text>
                    <Text style={[styles.bigValueText, { color: statusColor }]}>
                      {snapshot && snapshot.totalRemainingSeconds > 0
                        ? formatRemainingLong(snapshot.totalRemainingSeconds)
                        : formatRemainingLong(0)}
                    </Text>
                  </View>
                  {hasPeriodic && snapshot && (
                    <View style={styles.rightAlignedStat}>
                      <Text style={[styles.metricLabel, { color: colors.muted }]}>
                        {t('Monthly Limit')}
                      </Text>
                      <Text style={[styles.subStatText, { color: colors.title }]}>
                        {formatRemainingPlaytimeShort(
                          snapshot.periodicMaxSeconds,
                        )}
                      </Text>
                    </View>
                  )}
                </View>

                {hasPeriodic && (
                  <View
                    style={[
                      styles.progressTrack,
                      { backgroundColor: colors.trackBg },
                    ]}>
                    <View
                      style={[
                        styles.progressFill,
                        {
                          width: `${Math.round(periodicRemainingRatio * 100)}%`,
                          backgroundColor: statusColor,
                        },
                      ]}
                    />
                  </View>
                )}

                {hasPurchased && snapshot && (
                  <View
                    style={[
                      styles.breakdownBlock,
                      { borderTopColor: colors.divider },
                    ]}>
                    <View style={styles.breakdownRow}>
                      <Text
                        style={[
                          styles.breakdownLabel,
                          { color: colors.body },
                        ]}>
                        {t('Add-on Playtime Packs')}
                      </Text>
                      <Text
                        style={[
                          styles.breakdownValue,
                          { color: colors.title },
                        ]}>
                        {formatRemainingPlaytimeShort(
                          snapshot.purchasedRemainingSeconds,
                        )}
                      </Text>
                    </View>
                    {hasPeriodic && (
                      <Text style={[styles.policyNote, { color: colors.muted }]}>
                        {t('*Game Pass cloud playtime will be used first.')}
                      </Text>
                    )}
                  </View>
                )}

                {isExhausted && (
                  <Text style={styles.exhaustedNotice}>
                    {t(
                      'Monthly cloud hours exhausted. Free ad-supported 30-min sessions or Cloud Playtime Packs apply until reset.',
                    )}
                  </Text>
                )}
              </>
            ) : isAdSupported ? (
              <Text style={[styles.descText, { color: colors.body }]}>
                {t('Free cloud streaming is capped at 30 minutes per session.')}
              </Text>
            ) : (
              <View style={styles.errorWrap}>
                <Text style={[styles.stateText, { color: colors.muted }]}>
                  {t('Unable to load live cloud playtime from Xbox.')}
                </Text>
              </View>
            )}
          </View>
        </ScrollView>

        <Pressable
          onPress={onDismiss}
          style={({ pressed }) => [
            styles.doneButton,
            { backgroundColor: primary, opacity: pressed ? 0.85 : 1 },
          ]}>
          <Text style={styles.doneButtonText}>{t('Confirm')}</Text>
        </Pressable>
      </Modal>
    </Portal>
  );
};

const styles = StyleSheet.create({
  modalContainer: {
    alignSelf: 'center',
    borderRadius: 16,
    borderWidth: 1,
    padding: 16,
    overflow: 'hidden',
  },
  headerRow: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    marginBottom: 12,
  },
  headerTitleWrap: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 8,
  },
  headerTitle: {
    fontSize: 17,
    fontWeight: '700',
  },
  headerActions: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 6,
  },
  iconBtn: {
    padding: 4,
  },
  scrollContent: {
    gap: 10,
    paddingBottom: 6,
  },
  sectionCard: {
    borderRadius: 12,
    borderWidth: 1,
    padding: 14,
    gap: 10,
  },
  summaryTopRow: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
  },
  tierTagRow: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 6,
  },
  tierDot: {
    width: 8,
    height: 8,
    borderRadius: 4,
  },
  tierNameText: {
    fontSize: 15,
    fontWeight: '700',
  },
  resetText: {
    fontSize: 12,
    fontWeight: '500',
  },
  loadingWrap: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 10,
    paddingVertical: 12,
  },
  errorWrap: {
    gap: 10,
    paddingVertical: 6,
  },
  errorText: {
    fontSize: 12,
    color: '#EF4444',
    lineHeight: 17,
  },
  retryBtn: {
    alignSelf: 'flex-start',
    paddingHorizontal: 12,
    paddingVertical: 6,
    borderRadius: 8,
    borderWidth: 1,
  },
  retryBtnText: {
    fontSize: 12,
    fontWeight: '700',
  },
  stateText: {
    fontSize: 13,
  },
  unlimitedWrap: {
    gap: 4,
  },
  quotaNumbersRow: {
    flexDirection: 'row',
    alignItems: 'flex-end',
    justifyContent: 'space-between',
    gap: 10,
  },
  quotaLeftStat: {
    flex: 1,
  },
  metricLabel: {
    fontSize: 12,
    fontWeight: '600',
  },
  bigValueText: {
    fontSize: 19,
    fontWeight: '800',
    marginTop: 2,
  },
  rightAlignedStat: {
    alignItems: 'flex-end',
  },
  subStatText: {
    fontSize: 15,
    fontWeight: '700',
    marginTop: 2,
  },
  progressTrack: {
    height: 8,
    borderRadius: 4,
    overflow: 'hidden',
  },
  progressFill: {
    height: '100%',
    borderRadius: 4,
  },
  breakdownBlock: {
    borderTopWidth: 1,
    paddingTop: 10,
    gap: 6,
  },
  breakdownRow: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
  },
  breakdownLabel: {
    fontSize: 13,
    fontWeight: '500',
  },
  breakdownValue: {
    fontSize: 13,
    fontWeight: '700',
  },
  policyNote: {
    fontSize: 11,
    marginTop: 2,
  },
  exhaustedNotice: {
    fontSize: 12,
    color: '#EF4444',
    lineHeight: 17,
  },
  descText: {
    fontSize: 12,
    lineHeight: 18,
  },
  doneButton: {
    marginTop: 10,
    borderRadius: 10,
    paddingVertical: 10,
    alignItems: 'center',
  },
  doneButtonText: {
    color: '#FFFFFF',
    fontSize: 14,
    fontWeight: '700',
  },
});

export default React.memo(CloudPlaytimeModal);

import React from 'react';
import {
  FlatList,
  Platform,
  ScrollView,
  StyleSheet,
  View,
  useWindowDimensions,
} from 'react-native';
import {
  ActivityIndicator,
  Button,
  Icon,
  ProgressBar,
  Searchbar,
  Text,
  TouchableRipple,
  useTheme,
} from 'react-native-paper';
import {useIsFocused} from '@react-navigation/native';
import {useTranslation} from 'react-i18next';
import {useSelector} from 'react-redux';
import AchievementImage from '../components/AchievementImage';
import AchievementMenu from '../components/AchievementMenu';
import GamepadFooterHints from '../components/GamepadFooterHints';
import type XstsToken from '../tokens/xststoken';
import type {NavigationProp} from '../types/navigation';
import useAchievementPages from '../utils/useAchievementPages';
import {
  useGamepadActiveState,
  useGamepadNavigation,
} from '../utils/useGamepadNavigation';
import WebApi from '../web';
import {
  achievementGameProgress,
  achievementNumber,
  detailArtwork,
  gameArtwork,
  gamerscoreCompletion,
  type AchievementArtwork,
  type AchievementGame,
} from '../web/achievements';

type Filter = 'all' | 'not-started' | 'started' | 'complete';
type Sort = 'xbox' | 'name' | 'recent' | 'score' | 'completion';

const gameKey = (game: AchievementGame) => game.titleId;

function GameRow({
  game,
  artwork,
  artworkRevision,
  focused,
  onPress,
}: {
  game: AchievementGame;
  artwork?: AchievementArtwork;
  artworkRevision: number;
  focused: boolean;
  onPress: () => void;
}) {
  const {t} = useTranslation();
  const {colors} = useTheme();
  const completion = gamerscoreCompletion(game);

  return (
    <TouchableRipple
      onPress={onPress}
      accessibilityRole="button"
      accessibilityState={{selected: focused}}
      style={[
        styles.gameRow,
        {
          backgroundColor:
            completion === 1
              ? colors.secondaryContainer
              : colors.elevation.level1,
          borderColor: focused ? colors.primary : colors.outlineVariant,
        },
      ]}>
      <View style={styles.gameRowContent}>
        <View style={styles.thumbnail}>
          <AchievementImage
            uris={gameArtwork(game, artwork)}
            icon="gamepad-variant"
            revision={artworkRevision}
          />
        </View>
        <View style={styles.gameCopy}>
          <Text variant="titleSmall" numberOfLines={2}>
            {game.name}
          </Text>
          <View style={styles.meta}>
            {completion !== undefined && (
              <Text
                variant="bodySmall"
                style={{color: colors.onSurfaceVariant}}>
                {game.currentGamerscore?.toLocaleString()} /{' '}
                {game.maxGamerscore?.toLocaleString()} G
              </Text>
            )}
            {game.earnedAchievements !== undefined && (
              <View style={styles.unlocks}>
                <Icon
                  source="trophy-outline"
                  size={13}
                  color={colors.onSurfaceVariant}
                />
                <Text
                  variant="bodySmall"
                  style={{color: colors.onSurfaceVariant}}>
                  {t('Achievement unlock count', {
                    count: game.earnedAchievements,
                  })}
                </Text>
              </View>
            )}
            {completion !== undefined && (
              <Text variant="labelMedium" style={styles.percent}>
                {Math.floor(completion * 100)}%
              </Text>
            )}
          </View>
          {completion !== undefined && (
            <ProgressBar
              progress={completion}
              style={styles.bar}
              accessibilityLabel={t('Gamerscore progress')}
            />
          )}
        </View>
        <Icon
          source="chevron-right"
          size={20}
          color={colors.onSurfaceVariant}
        />
      </View>
    </TouchableRipple>
  );
}

function AchivementScreen({navigation}: {navigation: NavigationProp}) {
  const {t} = useTranslation();
  const {colors} = useTheme();
  const screenFocused = useIsFocused();
  const {width} = useWindowDimensions();
  const columns = width >= 620 ? 2 : 1;
  const webToken = useSelector(
    (state: {webToken: XstsToken}) => state.webToken,
  );
  const webApi = React.useMemo(() => new WebApi(webToken), [webToken]);
  const fetchPage = React.useCallback(
    (cursor: string | undefined, signal: AbortSignal) =>
      webApi.getAchievementGames(cursor, signal),
    [webApi],
  );
  const {items, loading, refreshing, error, hasMore, load} =
    useAchievementPages(fetchPage, gameKey);
  const [artwork, setArtwork] =
    React.useState<Map<string, AchievementArtwork>>();
  const [gamerscore, setGamerscore] = React.useState<number>();
  const [refreshCount, setRefreshCount] = React.useState(0);
  const [search, setSearch] = React.useState('');
  const [filter, setFilter] = React.useState<Filter>('all');
  const [sort, setSort] = React.useState<Sort>('xbox');
  const [gamepadActive, setGamepadActive] = useGamepadActiveState();
  const [focusedIndex, setFocusedIndex] = React.useState(0);
  const list = React.useRef<FlatList<AchievementGame>>(null);

  React.useEffect(() => {
    setArtwork(undefined);
    setGamerscore(undefined);
  }, [webApi]);

  React.useEffect(() => {
    const controller = new AbortController();
    const {signal} = controller;
    webApi
      .getAchievementArtwork(signal)
      .then(value => {
        if (!signal.aborted) {
          setArtwork(value);
        }
      })
      .catch(() => {});
    webApi
      .getUserProfile(signal)
      .then(profile => {
        if (!signal.aborted) {
          setGamerscore(achievementNumber(profile.Gamerscore));
        }
      })
      .catch(() => {});
    return () => controller.abort();
  }, [webApi, refreshCount]);

  const term = search.trim().toLocaleLowerCase();
  const {games, spotlight, completeCount, unlockedCount, missingUnlocks} =
    React.useMemo(() => {
      const visible: AchievementGame[] = [];
      let featured: AchievementGame | undefined;
      let complete = 0;
      let unlocked = 0;
      let missing = false;
      for (const game of items) {
        const progress = achievementGameProgress(game);
        complete += Number(progress === 'complete');
        unlocked += game.earnedAchievements ?? 0;
        missing ||= game.earnedAchievements === undefined;
        if (
          !game.name.toLocaleLowerCase().includes(term) ||
          (filter !== 'all' && progress !== filter)
        ) {
          continue;
        }
        visible.push(game);
        if (!featured || compareSpotlight(game, featured) < 0) {
          featured = game;
        }
      }
      if (sort !== 'xbox') {
        visible.sort((a, b) => {
          const name = a.name.localeCompare(b.name);
          switch (sort) {
            case 'recent':
              return (b.lastUnlock ?? 0) - (a.lastUnlock ?? 0) || name;
            case 'score':
              return (
                (b.currentGamerscore ?? -1) - (a.currentGamerscore ?? -1) ||
                name
              );
            case 'completion':
              return (
                (gamerscoreCompletion(b) ?? -1) -
                  (gamerscoreCompletion(a) ?? -1) || name
              );
            default:
              return name;
          }
        });
      }
      return {
        games: visible,
        spotlight: featured,
        completeCount: complete,
        unlockedCount: unlocked,
        missingUnlocks: missing,
      };
    }, [items, term, filter, sort]);

  const activeIndex = Math.min(focusedIndex, Math.max(0, games.length - 1));
  const openGame = (game: AchievementGame) => {
    navigation.navigate('AchivementDetail', {
      titleId: game.titleId,
      name: game.name,
      artwork: artwork ? detailArtwork(artwork.get(game.titleId)) : undefined,
    });
  };

  const refresh = () => {
    load(false, true);
    setRefreshCount(count => count + 1);
  };
  const retry = () => {
    if (hasMore) {
      load(true);
    } else {
      refresh();
    }
  };

  const moveFocus = (delta: number) => {
    setFocusedIndex(index =>
      Math.max(0, Math.min(games.length - 1, index + delta)),
    );
  };
  const showFocus = Platform.isTV || gamepadActive;
  useGamepadNavigation({
    enabled: screenFocused,
    onUp: () => moveFocus(-columns),
    onDown: () => moveFocus(columns),
    onLeft: columns > 1 ? () => moveFocus(-1) : undefined,
    onRight: columns > 1 ? () => moveFocus(1) : undefined,
    onSelect: () => {
      if (games[activeIndex]) {
        openGame(games[activeIndex]);
      } else if (error) {
        retry();
      }
    },
    onActionX: () => {
      if (!loading) {
        error ? retry() : refresh();
      }
    },
    onBack: () => navigation.goBack?.(),
  });

  React.useEffect(() => {
    if (screenFocused && showFocus && games.length) {
      list.current?.scrollToIndex({
        index: Math.floor(activeIndex / columns),
        viewPosition: 0.55,
        animated: true,
      });
    }
  }, [activeIndex, columns, games.length, screenFocused, showFocus]);

  const header = (
    <View style={styles.header}>
      <View style={styles.heading}>
        <Text style={styles.headingText} variant="bodyMedium">
          {t('Your Xbox progress, games and unlocks')}
        </Text>
        <Button
          compact
          mode="outlined"
          icon="refresh"
          disabled={loading}
          onPress={refresh}>
          {t('Refresh')}
        </Button>
      </View>
      {items.length > 0 && (
        <View style={styles.summary}>
          <SummaryItem
            icon="medal-outline"
            label={t('Total Gamerscore')}
            value={gamerscore?.toLocaleString() ?? '—'}
          />
          <SummaryItem
            icon="trophy-outline"
            label={t('Achievements unlocked')}
            value={
              unlockedCount.toLocaleString() +
              (hasMore || missingUnlocks ? '+' : '')
            }
            detail={t('Achievement game count', {count: items.length})}
          />
          <SummaryItem
            icon="check-decagram-outline"
            label={t('Full Gamerscore')}
            value={completeCount.toLocaleString() + (hasMore ? '+' : '')}
            detail={t('Games with all points earned')}
          />
        </View>
      )}
      {spotlight && (
        <View style={styles.feature}>
          <AchievementImage
            uris={gameArtwork(spotlight, artwork?.get(spotlight.titleId), true)}
            revision={refreshCount}
          />
          <View style={styles.featureShade}>
            <Text variant="labelLarge" style={styles.featureLabel}>
              {t(
                achievementGameProgress(spotlight) === 'started'
                  ? 'Continue your achievement hunt'
                  : 'Explore your achievement history',
              )}
            </Text>
            <Text variant="headlineSmall" style={styles.featureText}>
              {spotlight.name}
            </Text>
            {spotlight.currentGamerscore !== undefined &&
              spotlight.maxGamerscore !== undefined && (
                <Text variant="bodyMedium" style={styles.featureText}>
                  {spotlight.currentGamerscore.toLocaleString()} /{' '}
                  {spotlight.maxGamerscore.toLocaleString()} G
                </Text>
              )}
            <Button
              mode="contained"
              compact
              onPress={() => openGame(spotlight)}>
              {t('View achievements')}
            </Button>
          </View>
        </View>
      )}
      {items.length > 0 && (
        <>
          <Searchbar
            placeholder={t('Search game')}
            value={search}
            maxLength={100}
            onChangeText={value => {
              setSearch(value);
              setFocusedIndex(0);
            }}
          />
          <ScrollView
            horizontal
            keyboardShouldPersistTaps="handled"
            showsHorizontalScrollIndicator={false}
            contentContainerStyle={styles.filters}>
            <AchievementMenu<Filter>
              label={t('Filter achievement games')}
              value={filter}
              options={[
                ['all', t('All progress')],
                ['not-started', t('No unlocks')],
                ['started', t('In progress')],
                ['complete', t('Full Gamerscore')],
              ]}
              onChange={value => {
                setFilter(value);
                setFocusedIndex(0);
              }}
            />
            <AchievementMenu<Sort>
              label={t('Sort')}
              value={sort}
              options={[
                ['xbox', t('Xbox order')],
                ['name', t('Title A–Z')],
                ['recent', t('Last unlock')],
                ['score', t('Gamerscore earned')],
                ['completion', t('Gamerscore progress')],
              ]}
              onChange={value => {
                setSort(value);
                setFocusedIndex(0);
              }}
            />
            {(search || filter !== 'all') && (
              <Button
                compact
                onPress={() => {
                  setSearch('');
                  setFilter('all');
                  setFocusedIndex(0);
                }}>
                {t('Clear filters')}
              </Button>
            )}
          </ScrollView>
          <Text variant="bodySmall" style={{color: colors.onSurfaceVariant}}>
            {t('Achievement games shown', {
              visible: games.length,
              total: items.length,
            })}
          </Text>
        </>
      )}
      {loading && (
        <View style={styles.status} accessibilityLiveRegion="polite">
          <ActivityIndicator size="small" />
          <Text>
            {t(
              hasMore && !refreshing
                ? 'Loading remaining game history'
                : 'Loading...',
            )}
          </Text>
        </View>
      )}
      {error && (
        <View style={styles.status} accessibilityLiveRegion="polite">
          <Text style={styles.statusText}>
            {t(
              hasMore
                ? 'Achievement game history incomplete'
                : items.length
                ? 'Could not refresh achievements'
                : 'Could not load achievement games',
            )}
          </Text>
          <Button compact onPress={retry}>
            {t('Retry')}
          </Button>
        </View>
      )}
    </View>
  );

  return (
    <View
      style={styles.container}
      onTouchStart={() => {
        if (!Platform.isTV) {
          setGamepadActive(false);
        }
      }}>
      <FlatList
        key={columns}
        ref={list}
        data={games}
        numColumns={columns}
        keyExtractor={gameKey}
        contentContainerStyle={[
          styles.content,
          showFocus && styles.gamepadContent,
        ]}
        columnWrapperStyle={columns > 1 ? styles.columns : undefined}
        ListHeaderComponent={header}
        ItemSeparatorComponent={GameSeparator}
        ListEmptyComponent={
          !(loading || error) ? (
            <Text style={styles.empty}>
              {t(
                items.length
                  ? 'No matching achievement games'
                  : 'No achievement game history',
              )}
            </Text>
          ) : undefined
        }
        keyboardShouldPersistTaps="handled"
        onRefresh={refresh}
        refreshing={refreshing}
        onScrollToIndexFailed={({index, averageItemLength}) => {
          list.current?.scrollToOffset({
            offset: index * averageItemLength,
            animated: true,
          });
        }}
        renderItem={({item, index}) => (
          <View style={columns === 2 ? styles.halfWidth : undefined}>
            <GameRow
              game={item}
              artwork={artwork?.get(item.titleId)}
              artworkRevision={refreshCount}
              focused={showFocus && activeIndex === index}
              onPress={() => {
                setFocusedIndex(index);
                openGame(item);
              }}
            />
          </View>
        )}
      />
      <GamepadFooterHints
        visible={showFocus}
        hints={[
          {button: 'A', label: t('Select')},
          {button: 'X', label: t(error ? 'Retry' : 'Refresh')},
          {button: 'B', label: t('Back')},
        ]}
      />
    </View>
  );
}

function compareSpotlight(a: AchievementGame, b: AchievementGame) {
  const started = (game: AchievementGame) =>
    Number(achievementGameProgress(game) === 'started');
  return (
    started(b) - started(a) ||
    (b.lastUnlock ?? 0) - (a.lastUnlock ?? 0) ||
    (gamerscoreCompletion(b) ?? -1) - (gamerscoreCompletion(a) ?? -1)
  );
}

function SummaryItem({
  icon,
  label,
  value,
  detail,
}: {
  icon: string;
  label: string;
  value: string;
  detail?: string;
}) {
  const {colors} = useTheme();
  return (
    <View style={styles.summaryItem}>
      <View
        style={[
          styles.summaryIcon,
          {backgroundColor: colors.secondaryContainer},
        ]}>
        <Icon source={icon} size={22} color={colors.onSecondaryContainer} />
      </View>
      <Text variant="labelMedium" style={{color: colors.onSurfaceVariant}}>
        {label}
      </Text>
      <Text variant="titleLarge">{value}</Text>
      {detail && (
        <Text variant="bodySmall" style={{color: colors.onSurfaceVariant}}>
          {detail}
        </Text>
      )}
    </View>
  );
}

function GameSeparator() {
  return <View style={styles.separator} />;
}

const styles = StyleSheet.create({
  container: {flex: 1},
  content: {padding: 16, paddingBottom: 24},
  gamepadContent: {paddingBottom: 106},
  header: {gap: 14, marginBottom: 12},
  heading: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'space-between',
    gap: 8,
  },
  headingText: {flex: 1},
  summary: {flexDirection: 'row', gap: 12},
  summaryItem: {flex: 1, gap: 5},
  summaryIcon: {
    width: 40,
    height: 40,
    borderRadius: 20,
    alignItems: 'center',
    justifyContent: 'center',
  },
  feature: {borderRadius: 14, overflow: 'hidden', backgroundColor: '#182923'},
  featureShade: {
    backgroundColor: 'rgba(13, 25, 21, 0.72)',
    minHeight: 175,
    padding: 18,
    justifyContent: 'flex-end',
    alignItems: 'flex-start',
    gap: 6,
  },
  featureLabel: {color: '#BDE9C6'},
  featureText: {color: '#FFFFFF'},
  filters: {gap: 8, alignItems: 'center'},
  status: {flexDirection: 'row', alignItems: 'center', gap: 8},
  statusText: {flex: 1},
  columns: {gap: 10},
  halfWidth: {width: '50%', flexShrink: 1},
  separator: {height: 10},
  gameRow: {borderWidth: 2, borderRadius: 12, overflow: 'hidden'},
  gameRowContent: {
    padding: 12,
    flexDirection: 'row',
    alignItems: 'center',
    gap: 10,
  },
  thumbnail: {width: 49, height: 49, borderRadius: 9, overflow: 'hidden'},
  gameCopy: {flex: 1},
  meta: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    alignItems: 'center',
    columnGap: 8,
    rowGap: 4,
    marginTop: 5,
  },
  unlocks: {flexDirection: 'row', alignItems: 'center', gap: 3},
  percent: {marginLeft: 'auto'},
  bar: {marginTop: 7, height: 5, borderRadius: 3},
  empty: {paddingVertical: 12},
});

export default AchivementScreen;

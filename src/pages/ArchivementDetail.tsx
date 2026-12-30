import React from 'react';
import {
  FlatList,
  Platform,
  StyleSheet,
  View,
  useWindowDimensions,
} from 'react-native';
import {
  ActivityIndicator,
  Button,
  ProgressBar,
  Searchbar,
  SegmentedButtons,
  Text,
} from 'react-native-paper';
import {useIsFocused} from '@react-navigation/native';
import {useTranslation} from 'react-i18next';
import {useSelector} from 'react-redux';
import AchievementImage from '../components/AchievementImage';
import AchievementMenu from '../components/AchievementMenu';
import ArchivementItem from '../components/ArchivementItem';
import type XstsToken from '../tokens/xststoken';
import type {NavigationProp} from '../types/navigation';
import useAchievementPages from '../utils/useAchievementPages';
import {useGamepadNavigation} from '../utils/useGamepadNavigation';
import WebApi from '../web';
import {detailArtwork, type AchievementDetail} from '../web/achievements';

type Filter = 'all' | 'unlocked' | 'locked';
type Sort = 'xbox' | 'recent' | 'name' | 'points';
type Params = {titleId: string; name: string; artwork?: string[]};

const achievementKey = (item: AchievementDetail) => item.id;

function ArchivementDetail({
  navigation,
  route,
}: {
  navigation: NavigationProp;
  route: {params?: Params};
}) {
  const {t} = useTranslation();
  const isFocused = useIsFocused();
  const {width, height} = useWindowDimensions();
  const columns = width >= 760 ? 2 : 1;
  const titleId = route.params?.titleId ?? '';
  const name = route.params?.name;
  const artwork = route.params?.artwork;
  const webToken = useSelector(
    (state: {webToken: XstsToken}) => state.webToken,
  );
  const webApi = React.useMemo(() => new WebApi(webToken), [webToken]);
  const fetchPage = React.useCallback(
    (cursor: string | undefined, signal: AbortSignal) =>
      webApi.getAchievementDetails(titleId, cursor, signal),
    [titleId, webApi],
  );
  const {items, loading, refreshing, hasMore, error, load} =
    useAchievementPages(fetchPage, achievementKey);
  const [filter, setFilter] = React.useState<Filter>('all');
  const [sort, setSort] = React.useState<Sort>('xbox');
  const [search, setSearch] = React.useState('');
  const [loadedArtwork, setLoadedArtwork] = React.useState(artwork ?? []);
  const [artworkRefresh, setArtworkRefresh] = React.useState(0);
  const list = React.useRef<FlatList<AchievementDetail>>(null);
  const offset = React.useRef(0);

  React.useLayoutEffect(() => {
    navigation.setOptions?.({title: name || t('Achivements')});
  }, [name, navigation, t]);

  React.useEffect(() => {
    setLoadedArtwork(artwork ?? []);
  }, [artwork, titleId, webApi]);

  React.useEffect(() => {
    if (!titleId || (artwork && artworkRefresh === 0)) {
      return;
    }
    const controller = new AbortController();
    const {signal} = controller;
    webApi
      .getAchievementArtwork(signal)
      .then(titles => {
        if (!signal.aborted) {
          setLoadedArtwork(detailArtwork(titles.get(titleId)));
        }
      })
      .catch(() => {});
    return () => controller.abort();
  }, [artwork, artworkRefresh, titleId, webApi]);

  const stepFilter = (delta: number) => {
    const filters = ['all', 'unlocked', 'locked'] as const;
    setFilter(
      value =>
        filters[
          Math.max(
            0,
            Math.min(filters.length - 1, filters.indexOf(value) + delta),
          )
        ],
    );
  };
  const scroll = (delta: number) => {
    list.current?.scrollToOffset({
      offset: Math.max(0, offset.current + delta * height * 0.55),
      animated: true,
    });
  };
  const retry = () => load(hasMore);
  const refresh = () => {
    load(false, true);
    setArtworkRefresh(count => count + 1);
  };
  useGamepadNavigation({
    enabled: isFocused,
    onLeft: () => stepFilter(-1),
    onRight: () => stepFilter(1),
    onUp: () => scroll(-1),
    onDown: () => scroll(1),
    onActionX: () => {
      if (!loading) {
        error ? retry() : refresh();
      }
    },
    onBack: () => navigation.goBack?.(),
  });

  const term = search.trim().toLocaleLowerCase();
  const {visible, unlocked} = React.useMemo(() => {
    const results = items.filter(item => {
      if (filter !== 'all' && item.unlocked !== (filter === 'unlocked')) {
        return false;
      }
      const displayName = item.hidden
        ? t('Secret achievement')
        : item.name ?? t('Unnamed achievement');
      const description = item.hidden
        ? t('Unlock this achievement to reveal its details')
        : item.description;
      return [displayName, description].some(text =>
        text?.toLocaleLowerCase().includes(term),
      );
    });
    if (sort !== 'xbox') {
      results.sort((a, b) => {
        const points =
          sort === 'points' ? (b.gamerscore ?? -1) - (a.gamerscore ?? -1) : 0;
        const recent =
          sort === 'recent' ? (b.unlockedAt ?? 0) - (a.unlockedAt ?? 0) : 0;
        return points || recent || (a.name ?? '').localeCompare(b.name ?? '');
      });
    }
    return {
      visible: results,
      unlocked: items.reduce((total, item) => total + Number(item.unlocked), 0),
    };
  }, [items, filter, sort, t, term]);

  return (
    <FlatList
      key={columns}
      ref={list}
      numColumns={columns}
      data={visible}
      keyExtractor={achievementKey}
      contentContainerStyle={styles.content}
      columnWrapperStyle={columns > 1 ? styles.columns : undefined}
      ListHeaderComponent={
        <View style={styles.header}>
          <View style={styles.hero}>
            <AchievementImage uris={loadedArtwork} revision={artworkRefresh} />
            <View style={styles.heroShade}>
              <Text variant="headlineSmall" style={styles.heroText}>
                {name || t('Achivements')}
              </Text>
              {items.length > 0 && (
                <>
                  <Text variant="bodyMedium" style={styles.heroText}>
                    {t(
                      hasMore
                        ? 'Achievement detail partial count'
                        : 'Achievement detail count',
                      {unlocked, total: items.length},
                    )}
                  </Text>
                  {!hasMore && (
                    <ProgressBar
                      progress={unlocked / items.length}
                      style={styles.progress}
                      accessibilityLabel={t('Achievements unlocked')}
                    />
                  )}
                </>
              )}
              <Button
                icon="refresh"
                mode="contained-tonal"
                compact
                disabled={loading}
                onPress={refresh}>
                {t('Refresh')}
              </Button>
            </View>
          </View>
          {items.length > 0 && (
            <>
              <SegmentedButtons
                density="small"
                value={filter}
                onValueChange={value => setFilter(value as Filter)}
                buttons={[
                  {value: 'all', label: t('All')},
                  {value: 'unlocked', label: t('Unlocked')},
                  {value: 'locked', label: t('Lock')},
                ]}
              />
              <Searchbar
                placeholder={t('Search achievements')}
                value={search}
                onChangeText={setSearch}
                maxLength={100}
              />
              <View style={styles.toolbar}>
                <AchievementMenu<Sort>
                  label={t('Sort')}
                  value={sort}
                  options={[
                    ['xbox', t('Xbox order')],
                    ['recent', t('Recently unlocked')],
                    ['name', t('Name A–Z')],
                    ['points', t('Gamerscore earned')],
                  ]}
                  onChange={setSort}
                />
                {(term || filter !== 'all') && (
                  <Button
                    compact
                    onPress={() => {
                      setFilter('all');
                      setSearch('');
                    }}>
                    {t('Clear filters')}
                  </Button>
                )}
              </View>
            </>
          )}
          {loading && (
            <View style={styles.status} accessibilityLiveRegion="polite">
              <ActivityIndicator size="small" />
              <Text>
                {t(
                  hasMore && !refreshing
                    ? 'Loading remaining achievements'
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
                    ? 'Achievement details incomplete'
                    : items.length
                    ? 'Could not refresh achievements'
                    : 'Could not load achievement details',
                )}
              </Text>
              <Button compact onPress={retry}>
                {t('Retry')}
              </Button>
            </View>
          )}
        </View>
      }
      ListEmptyComponent={
        !(loading || error) ? (
          <Text style={styles.empty}>
            {t(items.length ? 'No matching achievements' : 'NoData')}
          </Text>
        ) : undefined
      }
      onRefresh={refresh}
      refreshing={refreshing}
      keyboardShouldPersistTaps="handled"
      scrollEventThrottle={Platform.isTV ? 16 : 64}
      onScroll={({nativeEvent}) => {
        offset.current = nativeEvent.contentOffset.y;
      }}
      renderItem={({item}) => (
        <View style={columns === 2 ? styles.halfWidth : undefined}>
          <ArchivementItem item={item} />
        </View>
      )}
    />
  );
}

const styles = StyleSheet.create({
  content: {padding: 16, paddingBottom: 24},
  header: {gap: 12, marginBottom: 12},
  hero: {borderRadius: 14, overflow: 'hidden', backgroundColor: '#182923'},
  heroShade: {
    backgroundColor: 'rgba(13, 25, 21, 0.72)',
    minHeight: 175,
    padding: 18,
    justifyContent: 'flex-end',
    alignItems: 'flex-start',
    gap: 8,
  },
  heroText: {color: '#FFFFFF'},
  progress: {width: 200, maxWidth: '100%', height: 5, borderRadius: 3},
  toolbar: {flexDirection: 'row', alignItems: 'center', gap: 8},
  status: {flexDirection: 'row', alignItems: 'center', gap: 8},
  statusText: {flex: 1},
  columns: {gap: 10},
  halfWidth: {width: '50%', flexShrink: 1},
  empty: {paddingVertical: 12},
});

export default ArchivementDetail;

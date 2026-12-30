import {useCallback, useEffect, useRef, useState} from 'react';
import {AchievementPage} from '../web/achievements';

type FetchPage<Item> = (
  cursor: string | undefined,
  signal: AbortSignal,
) => Promise<AchievementPage<Item>>;

export default function useAchievementPages<Item>(
  fetchPage: FetchPage<Item>,
  key: (item: Item) => string,
) {
  const [state, setState] = useState({
    items: [] as Item[],
    hasMore: false,
    loading: true,
    refreshing: false,
    error: false,
  });
  const active = useRef<AbortController>();
  const history = useRef<{
    items: Map<string, Item>;
    seen: Set<string | undefined>;
    next?: string;
  }>();

  const load = useCallback(
    async (resume = false, refreshing = false) => {
      active.current?.abort();
      const controller = new AbortController();
      active.current = controller;
      const {signal} = controller;
      const pages =
        resume && history.current
          ? history.current
          : {
              items: new Map<string, Item>(),
              seen: new Set<string | undefined>(),
              next: undefined,
            };
      history.current = pages;
      setState(previous => ({
        ...previous,
        loading: true,
        refreshing,
        error: false,
      }));

      try {
        do {
          const cursor = pages.next;
          const page = await fetchPage(cursor, signal);
          if (signal.aborted) {
            return;
          }
          pages.seen.add(cursor);
          page.items.forEach(item => pages.items.set(key(item), item));
          pages.next = pages.seen.has(page.next) ? undefined : page.next;
          setState({
            items: Array.from(pages.items.values()),
            hasMore: Boolean(pages.next),
            loading: Boolean(pages.next),
            refreshing: false,
            error: false,
          });
        } while (pages.next);
      } catch {
        if (!signal.aborted) {
          setState(previous => ({
            ...previous,
            loading: false,
            refreshing: false,
            error: true,
          }));
        }
      }
    },
    [fetchPage, key],
  );

  useEffect(() => {
    setState({
      items: [],
      hasMore: false,
      loading: true,
      refreshing: false,
      error: false,
    });
    load();
    return () => active.current?.abort();
  }, [load]);

  return {...state, load};
}

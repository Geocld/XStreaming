export type AchievementPage<Item> = {items: Item[]; next?: string};

export type AchievementGame = {
  titleId: string;
  name: string;
  earnedAchievements?: number;
  currentGamerscore?: number;
  maxGamerscore?: number;
  displayImage?: string;
  lastUnlock?: number;
};

export type AchievementArtwork = {urls: string[]; landscape?: string};

export type AchievementDetail = {
  id: string;
  name?: string;
  description?: string;
  hidden: boolean;
  unlocked: boolean;
  unlockedAt?: number;
  gamerscore?: number;
  progress?: {current: number; target: number};
  image?: string;
};

export const achievementPageSize = 50;

function record(value: unknown): Record<string, unknown> | undefined {
  return value && typeof value === 'object' && !Array.isArray(value)
    ? (value as Record<string, unknown>)
    : undefined;
}

function string(value: unknown, max: number) {
  return typeof value === 'string' && value.length <= max && value.trim()
    ? value.trim()
    : undefined;
}

export function achievementNumber(value: unknown) {
  const number =
    typeof value === 'string' && /^\d{1,15}$/.test(value)
      ? Number(value)
      : value;
  return typeof number === 'number' &&
    Number.isSafeInteger(number) &&
    number >= 0
    ? number
    : undefined;
}

function titleId(value: unknown) {
  const id = typeof value === 'number' ? String(value) : value;
  return typeof id === 'string' && /^\d{1,10}$/.test(id) ? id : undefined;
}

function timestamp(value: unknown) {
  const time = typeof value === 'string' ? Date.parse(value) : NaN;
  return Number.isFinite(time) && time > 0 ? time : undefined;
}

export function readAchievementGame(
  value: unknown,
): AchievementGame | undefined {
  const row = record(value);
  const id = titleId(row?.titleId);
  const name = string(row?.name, 256);
  if (!row || !id || !name) {
    return undefined;
  }
  return {
    titleId: id,
    name,
    earnedAchievements: achievementNumber(row.earnedAchievements),
    currentGamerscore: achievementNumber(row.currentGamerscore),
    maxGamerscore: achievementNumber(row.maxGamerscore),
    displayImage: string(row.displayImage, 2048),
    lastUnlock: timestamp(row.lastUnlock),
  };
}

const squareTypes = ['Tile', 'FeaturePromotionalSquareArt', 'BoxArt', 'Poster'];
const wideTypes = [
  'TitledHeroArt',
  'Hero',
  'SuperHeroArt',
  'WideBackgroundImage',
];

export function readAchievementArtwork(response: unknown) {
  const titles = record(response)?.titles;
  if (!Array.isArray(titles)) {
    throw new Error('Invalid Xbox title history');
  }
  const artwork = new Map<string, AchievementArtwork>();
  for (const value of titles) {
    const row = record(value);
    const id = titleId(row?.titleId);
    if (!row || !id) {
      continue;
    }
    const images = new Map<string, string>();
    for (const entry of Array.isArray(row.images) ? row.images : []) {
      const image = record(entry);
      const type = string(image?.type, 64);
      const url = string(image?.url, 2048);
      if (type && url && !images.has(type)) {
        images.set(type, url);
      }
    }
    const urls = [
      string(row.displayImage, 2048),
      ...squareTypes.map(type => images.get(type)),
    ];
    artwork.set(id, {
      urls: urls.filter((url): url is string => Boolean(url)),
      landscape: wideTypes.map(type => images.get(type)).find(Boolean),
    });
  }
  return artwork;
}

const storeHosts = new Set([
  'store-images.s-microsoft.com',
  'store-images.microsoft.com',
]);
const artworkHosts = new Set([
  ...storeHosts,
  'images-eds-ssl.xboxlive.com',
  'images-eds.xboxlive.com',
  'avatar-ssl.xboxlive.com',
]);

function xboxArtwork(value: unknown, width?: number) {
  const source = string(value, 2048);
  if (!source) {
    return undefined;
  }
  let uri = source.startsWith('//') ? 'https:' + source : source;
  if (/^http:\/\/store-images\.(?:s-)?microsoft\.com\/image\//i.test(uri)) {
    uri = 'https:' + uri.slice(5);
  }
  try {
    const url = new URL(uri);
    if (
      url.protocol !== 'https:' ||
      !artworkHosts.has(url.hostname) ||
      url.port ||
      url.username ||
      url.password
    ) {
      return undefined;
    }
    if (
      width &&
      storeHosts.has(url.hostname) &&
      url.pathname.startsWith('/image/') &&
      !url.search
    ) {
      url.searchParams.set('w', String(width));
    }
    return url.href;
  } catch {
    return undefined;
  }
}

export function gameArtwork(
  game: AchievementGame,
  art?: AchievementArtwork,
  wide = false,
) {
  const landscape = art?.landscape;
  const square = [game.displayImage, ...(art?.urls ?? [])];
  const sources = wide ? [landscape, ...square] : [...square, landscape];
  return artworkUrls(sources, wide ? 1080 : 112);
}

export function detailArtwork(art?: AchievementArtwork) {
  return artworkUrls([art?.landscape, ...(art?.urls ?? [])], 1080);
}

function artworkUrls(sources: (string | undefined)[], width: number) {
  const urls = sources.map(source => xboxArtwork(source, width));
  return [...new Set(urls.filter((url): url is string => url !== undefined))];
}

export function readAchievementDetail(
  value: unknown,
): AchievementDetail | undefined {
  const row = record(value);
  const id = string(row?.id, 128);
  if (!row || !id) {
    return undefined;
  }
  const key = `${string(row.serviceConfigId, 128) ?? ''}:${id}`;
  const unlocked = row.progressState === 'Achieved';
  if (row.isSecret === true && !unlocked) {
    return {id: key, hidden: true, unlocked};
  }

  const progression = record(row.progression);
  const requirements = progression?.requirements;
  // Multiple requirements can be measured in different units.
  const objective =
    !unlocked && Array.isArray(requirements) && requirements.length === 1
      ? record(requirements[0])
      : undefined;
  const current = achievementNumber(objective?.current);
  const target = achievementNumber(objective?.target);
  const rewards = Array.isArray(row.rewards) ? row.rewards : [];
  const gamerscore = rewards
    .map(record)
    .find(reward => reward?.type === 'Gamerscore');
  const assets = Array.isArray(row.mediaAssets)
    ? row.mediaAssets.map(record)
    : [];
  const icons = assets.filter(asset => asset?.type === 'Icon');

  return {
    id: key,
    name: string(row.name, 256),
    description: string(
      unlocked ? row.description : row.lockedDescription,
      2000,
    ),
    hidden: false,
    unlocked,
    unlockedAt: unlocked ? timestamp(progression?.timeUnlocked) : undefined,
    gamerscore: achievementNumber(gamerscore?.value),
    progress:
      current !== undefined && target && current <= target
        ? {current, target}
        : undefined,
    image: [...icons, ...assets]
      .map(asset => xboxArtwork(asset?.url))
      .find(Boolean),
  };
}

export function readAchievementPage<Item>(
  response: unknown,
  field: 'titles' | 'achievements',
  read: (value: unknown) => Item | undefined,
): AchievementPage<Item> {
  const data = record(response);
  const rows = data?.[field];
  if (!Array.isArray(rows)) {
    throw new Error('Invalid Xbox achievements response');
  }
  const items: Item[] = [];
  for (const row of rows) {
    const item = read(row);
    if (item !== undefined) {
      items.push(item);
    }
  }
  const cursor = record(data?.pagingInfo)?.continuationToken;
  const next =
    typeof cursor === 'string' && cursor.length <= 4096 && cursor.trim()
      ? cursor
      : undefined;
  return {items, next};
}

export function gamerscoreCompletion(game: AchievementGame) {
  const {currentGamerscore, maxGamerscore} = game;
  return currentGamerscore !== undefined && maxGamerscore
    ? Math.min(currentGamerscore / maxGamerscore, 1)
    : undefined;
}

export function achievementGameProgress(game: AchievementGame) {
  if (gamerscoreCompletion(game) === 1) {
    return 'complete';
  }
  if ((game.earnedAchievements ?? 0) > 0 || (game.currentGamerscore ?? 0) > 0) {
    return 'started';
  }
  return game.earnedAchievements === 0 ? 'not-started' : 'unknown';
}

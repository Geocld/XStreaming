import axios from 'axios';

import TokenStore from '../xal/tokenstore';
import { getWebToken } from '../store/webTokenStore';
import { storage } from '../store/mmkv';
import { debugFactory } from './debug';

const log = debugFactory('XCloudUtils');

// Microsoft Xbox Cloud Gaming SIGL IDs from xbox.com/play
export const SIGL_GAME_PASS = 'af206485-e87d-4624-9007-cb7f6d0cc42e'; // AllGamePassGames
export const SIGL_RECENTLY_ADDED = '06323672-b8c8-43cc-b0de-32d5a9834749'; // Recently added
export const SIGL_UBISOFT_CLASSICS = '66ec875c-a391-44f5-9a54-a28bd6f976ce'; // Ubisoft+ Classics
export const SIGL_STREAM_YOUR_OWN = 'e4c1d680-2c70-45e4-a38d-8a292c68c700'; // Stream your own games
export const SIGL_LEAVING_SOON = '31ff2361-2772-4622-849b-f4f1abb4ad1b'; // Leaving soon
export const SIGL_STREAM_FREE_WITH_ADS = '51f14e5d-bdcb-4e04-b9cb-76e5057702df'; // Stream for free with ads (Fresno)

// Microsoft official Fresno / Free with Ads catalog product IDs
export const FRESNO_FREE_WITH_ADS_PRODUCT_IDS = new Set<string>([
  'BT5P2X999VH2', // Fortnite
  '9N0QWXC09MPT', // Once Human
  '9P4837D6TSFD', // Tom Clancy's Rainbow Six Siege - Free Access
  '9NNFG8BQRCXL', // Call of Duty: Warzone
  '9P22THR57FV7', // Call of Duty: Black Ops 6 - Launcher
  '9PMFDKG5F9R7', // Call of Duty: Modern Warfare III
  '9P6LNN3KZ75R', // Fortnite Battle Royale
  '9N872NBW5XG5', // Call of Duty: Modern Warfare II
  '9N76QGDS5GJR', // Where Winds Meet
  'C3B1V55CDL0C', // Brawlhalla
  '9PC5KKHSMCT5', // Fortnite OG
  '9NSSDJRBX2HD', // Fortnite Save the World
  '9PJFMVBP16CT', // LEGO Fortnite
  '9MZL842T57QN', // Fortnite Festival
  '9NHFDZRD753R', // LEGO Fortnite Brick Life
]);

// Validator for Free with Ads / F2P cloud stream titles
export const isFreeWithAdsTitle = (item: any): boolean => {
  if (!item) {
    return false;
  }
  const pid = String(
    item.productId || item.details?.productId || item.details?.ProductId || '',
  ).toUpperCase();
  if (pid && FRESNO_FREE_WITH_ADS_PRODUCT_IDS.has(pid)) {
    return true;
  }
  const details = item.details || {};
  const programs = details.programs || [];
  if (
    programs.some(
      (p: string) =>
        String(p).toUpperCase().includes('F2P') ||
        String(p).toUpperCase().includes('FRESNO'),
    )
  ) {
    return true;
  }
  const title = (
    item.ProductTitle ||
    item.title ||
    item.titleId ||
    ''
  ).toLowerCase();
  const freeKeywords = [
    'fortnite',
    'once human',
    'rainbow six',
    'warzone',
    'brawlhalla',
    'destiny 2',
    'apex legends',
    'fall guys',
    'roblox',
    'genshin',
    'zenless',
    'pubg',
    'warframe',
    'free access',
  ];
  if (freeKeywords.some(kw => title.includes(kw))) {
    return true;
  }
  return Boolean(details.isFreeInStore || details.freeAccess || item.isFree);
};

// Validator for Game Pass subscription titles (excludes F2P and buy-to-play games)
export const isGamePassSubscriptionTitle = (item: any): boolean => {
  if (!item) {
    return false;
  }
  const title = (item.ProductTitle || '').toLowerCase();

  // Exclude Free-to-Play titles
  const f2pTitles = [
    'fortnite',
    'warframe',
    'roblox',
    'destiny 2',
    'fall guys',
    'brawlhalla',
    'apex legends',
    'genshin',
    'zenless zone',
    'pubg',
  ];
  if (f2pTitles.some(kw => title.includes(kw))) {
    return false;
  }

  // Exclude Buy-to-Play titles
  const nonSubscriptionTitles = [
    'cyberpunk',
    'witcher 3',
    'hogwarts legacy',
    "baldur's gate 3",
    'grand theft auto v',
    'gta v',
    'red dead redemption',
    'nba 2k',
    'dying light 2',
    'elden ring',
    'star wars outlaws',
    'avatar: frontiers',
    'final fantasy xvi',
    'final fantasy vii',
    'dragons dogma 2',
    'suicide squad',
    'mortal kombat 1',
    'call of duty: modern warfare iii',
    'call of duty: modern warfare ii',
    'warhammer 40,000: space marine 2',
    'space marine 2',
    'black myth',
  ];
  if (nonSubscriptionTitles.some(kw => title.includes(kw))) {
    return false;
  }

  // Verify entitlement program if present
  const progs = item.details?.programs || [];
  const userProgs = item.details?.userPrograms || [];
  const userSubs = item.details?.userSubscriptions || [];
  const allPrograms = [...progs, ...userProgs, ...userSubs].map((p: string) =>
    String(p).toUpperCase(),
  );
  if (allPrograms.length > 0) {
    const hasGpProgram = allPrograms.some(
      p =>
        p.includes('GP') ||
        p.includes('GAMEPASS') ||
        p.includes('ULTIMATE') ||
        p.includes('PREMIUM') ||
        p.includes('ESSENTIAL') ||
        p.includes('STANDARD') ||
        p.includes('CORE') ||
        p.includes('EA'),
    );
    if (!hasGpProgram) {
      return false;
    }
  }

  return true;
};

export const isNativeTouchTitle = (item: any): boolean => {
  if (!item) {
    return false;
  }
  const details = item.details || {};
  const inputTypes = details.supportedInputTypes || item.supportedInputTypes;
  if (!Array.isArray(inputTypes)) {
    return false;
  }
  return inputTypes.some((type: any) => {
    const name =
      typeof type === 'string' ? type : type?.name || type?.Name || '';
    const normalized = String(name)
      .replace(/[\s_-]/g, '')
      .toLowerCase();
    return normalized === 'nativetouch';
  });
};

// Validator for authentic Ubisoft+ Classic titles
export const isUbisoftTitle = (item: any): boolean => {
  if (!item) {
    return false;
  }
  const title = (item.ProductTitle || '').toLowerCase();
  if (title.includes('shadows')) {
    return false;
  }
  const pub = (item.PublisherName || '').toLowerCase();
  const dev = (item.DeveloperName || '').toLowerCase();
  return (
    pub.includes('ubisoft') ||
    dev.includes('ubisoft') ||
    title.includes("assassin's creed") ||
    title.includes('far cry') ||
    title.includes('rainbow six') ||
    title.includes('watch dogs') ||
    title.includes('immortals fenyx') ||
    title.includes('for honor') ||
    title.includes('ghost recon') ||
    title.includes('the division') ||
    title.includes('the crew') ||
    title.includes('prince of persia') ||
    title.includes('riders republic') ||
    title.includes('skull and bones') ||
    title.includes('rayman') ||
    title.includes('steep') ||
    title.includes('transference')
  );
};

// Fetch titles from Microsoft SIGL endpoint and match with active cloud title map
export const fetchSiglTitles = async (
  siglId: string,
  titleMap: Record<string, any>,
  filterFn?: (item: any) => boolean,
): Promise<any[]> => {
  try {
    const res = await axios.get(
      `https://catalog.gamepass.com/sigls/v2?id=${siglId}&market=US&language=en-US`,
      { timeout: 10000 },
    );
    if (Array.isArray(res.data)) {
      const list: any[] = [];
      const seen = new Set<string>();
      res.data.forEach((item: any) => {
        if (!item?.id) {
          return;
        }
        const matched =
          titleMap[item.id] ||
          titleMap[item.id.toUpperCase()] ||
          titleMap[item.id.toLowerCase()];
        if (!matched) {
          return;
        }

        const key =
          matched.titleId || matched.XCloudTitleId || matched.productId;
        if (key && !seen.has(key)) {
          if (!filterFn || filterFn(matched)) {
            seen.add(key);
            list.push(matched);
          }
        }
      });
      return list;
    }
  } catch (e) {
    log.info(`fetchSiglTitles error for sigl ${siglId}:`, e);
  }
  return [];
};

// Region metadata display helper
export const getRegionDisplayInfo = (regionName: string) => {
  if (!regionName) {
    return { flag: '🌐', code: 'AUTO', name: 'Auto' };
  }
  const lower = regionName.toLowerCase();
  if (lower.includes('koreacentral') || lower.includes('korea')) {
    return { flag: '🇰🇷', code: 'KOR', name: 'Korea Central' };
  }
  if (lower.includes('japaneast') || lower.includes('japan')) {
    return { flag: '🇯🇵', code: 'JPN', name: 'Japan East' };
  }
  if (lower.includes('australiaeast') || lower.includes('australia')) {
    return { flag: '🇦🇺', code: 'AUS', name: 'Australia East' };
  }
  if (lower.includes('southeastasia') || lower.includes('singapore')) {
    return { flag: '🇸🇬', code: 'SGP', name: 'Southeast Asia' };
  }
  if (lower.includes('westus2') || lower.includes('westus')) {
    return { flag: '🇺🇸', code: 'USW', name: 'West US' };
  }
  if (lower.includes('eastus2') || lower.includes('eastus')) {
    return { flag: '🇺🇸', code: 'USE', name: 'East US' };
  }
  if (lower.includes('southcentralus')) {
    return { flag: '🇺🇸', code: 'USSC', name: 'South Central US' };
  }
  if (lower.includes('northcentralus')) {
    return { flag: '🇺🇸', code: 'USNC', name: 'North Central US' };
  }
  if (lower.includes('westeurope')) {
    return { flag: '🇪🇺', code: 'EUW', name: 'West Europe' };
  }
  if (lower.includes('northeurope')) {
    return { flag: '🇪🇺', code: 'EUN', name: 'North Europe' };
  }
  if (lower.includes('brazilsouth') || lower.includes('brazil')) {
    return { flag: '🇧🇷', code: 'BRA', name: 'Brazil South' };
  }
  if (lower.includes('india') || lower.includes('centralindia')) {
    return { flag: '🇮🇳', code: 'IND', name: 'India' };
  }
  if (lower.includes('chile')) {
    return { flag: '🇨🇱', code: 'CHL', name: 'Chile Central' };
  }
  if (lower.includes('mexico')) {
    return { flag: '🇲🇽', code: 'MEX', name: 'Mexico Central' };
  }
  if (lower.includes('uk') || lower.includes('unitedkingdom')) {
    return { flag: '🇬🇧', code: 'UK', name: 'United Kingdom' };
  }
  return {
    flag: '🌐',
    code: regionName.slice(0, 4).toUpperCase(),
    name: regionName,
  };
};

// Fast token offering check to instantly detect Free tier without network requests
export const detectTokenTier = (xCloudToken?: any): string | undefined => {
  if (!xCloudToken) {
    return undefined;
  }
  const offering =
    xCloudToken?.getOffering?.() ||
    xCloudToken?.offering ||
    (xCloudToken?.getDefaultRegion?.()?.baseUri?.includes('xgpuwebf2p')
      ? 'xgpuwebf2p'
      : undefined) ||
    (xCloudToken?.data?.offeringSettings?.regions?.some?.((r: any) =>
      r.baseUri?.includes('xgpuwebf2p'),
    )
      ? 'xgpuwebf2p'
      : undefined);

  if (offering === 'xgpuwebf2p') {
    return 'Free';
  }
  return undefined;
};

// Cached account tier management with user isolation
export const getCachedAccountTier = (userKey?: string): string => {
  if (userKey) {
    return storage.getString(`user.account_tier.${userKey}`) || '';
  }
  return '';
};

export const saveCachedAccountTier = (tier: string, userKey?: string) => {
  if (!tier) {
    return;
  }
  if (userKey) {
    storage.set(`user.account_tier.${userKey}`, tier);
    storage.set('user.account_tier_owner', userKey);
  }
  storage.set('user.account_tier', tier);
};

// Account tier detector from cloud titles (Free, Essential, Premium, Ultimate)
export const detectAccountTier = (
  titleResults: any[],
  xCloudToken?: any,
): string => {
  const offering =
    xCloudToken?.getOffering?.() ||
    xCloudToken?.offering ||
    (xCloudToken?.getDefaultRegion?.()?.baseUri?.includes('xgpuwebf2p')
      ? 'xgpuwebf2p'
      : undefined) ||
    (xCloudToken?.data?.offeringSettings?.regions?.some?.((r: any) =>
      r.baseUri?.includes('xgpuwebf2p'),
    )
      ? 'xgpuwebf2p'
      : undefined);

  if (offering === 'xgpuwebf2p') {
    return 'Free';
  }

  if (!Array.isArray(titleResults) || titleResults.length === 0) {
    return 'Free';
  }

  let detected = 'Free';
  let hasActiveSubscription = false;

  for (const item of titleResults) {
    if (!item) {
      continue;
    }
    const title = (
      item.ProductTitle ||
      item.title ||
      item.titleId ||
      ''
    ).toLowerCase();
    if (
      isFreeWithAdsTitle(item) ||
      title.includes('halo infinite') ||
      title.includes('fortnite') ||
      title.includes('brawlhalla') ||
      title.includes('destiny') ||
      title.includes('pubg') ||
      title.includes('roblox') ||
      title.includes('warframe') ||
      title.includes('apex legends') ||
      title.includes('fallout shelter') ||
      title.includes('kartrider') ||
      title.includes('world of tanks') ||
      title.includes('warzone') ||
      title.includes('the finals')
    ) {
      continue;
    }

    const rawSubs =
      item.details?.userSubscriptions || item.userSubscriptions || [];
    const rawProgs = item.details?.userPrograms || item.userPrograms || [];

    const subs = (Array.isArray(rawSubs) ? rawSubs : [rawSubs])
      .filter(Boolean)
      .map((s: any) => String(s).toUpperCase());
    const progs = (Array.isArray(rawProgs) ? rawProgs : [rawProgs])
      .filter(Boolean)
      .map((p: any) => String(p).toUpperCase());

    const all = [...subs, ...progs];
    if (all.length === 0) {
      continue;
    }

    if (
      all.some(
        s =>
          s.includes('ULTIMATE') ||
          s === 'XGPU' ||
          s === 'GPULTIMATE' ||
          s === 'XGPULTIMATE',
      )
    ) {
      return 'Ultimate';
    }

    if (
      all.some(
        s =>
          s.includes('PREMIUM') ||
          s.includes('STANDARD') ||
          s === 'GPPREMIUM' ||
          s === 'XGPPREMIUM' ||
          s === 'GPSTANDARD' ||
          s === 'XGPSTANDARD',
      )
    ) {
      detected = 'Premium';
      hasActiveSubscription = true;
    } else if (
      !hasActiveSubscription &&
      all.some(
        s =>
          s.includes('ESSENTIAL') ||
          s.includes('CORE') ||
          s === 'GPESSENTIAL' ||
          s === 'XGPESSENTIAL' ||
          s === 'GPCORE' ||
          s === 'XGPCORE',
      )
    ) {
      detected = 'Essential';
      hasActiveSubscription = true;
    }
  }

  if (!hasActiveSubscription) {
    return 'Free';
  }

  return detected;
};

// Build fast lookup map for product and title IDs
export const buildTitleLookupMap = (items: any[]): Record<string, any> => {
  const map: Record<string, any> = {};
  items.forEach((item: any) => {
    if (item.productId) {
      map[item.productId] = item;
      map[item.productId.toUpperCase()] = item;
      map[item.productId.toLowerCase()] = item;
    }
    if (item.details?.productId) {
      map[item.details.productId] = item;
      map[item.details.productId.toUpperCase()] = item;
      map[item.details.productId.toLowerCase()] = item;
    }
    if (item.titleId) {
      map[item.titleId] = item;
      map[item.titleId.toUpperCase()] = item;
    }
    if (item.XCloudTitleId) {
      map[item.XCloudTitleId] = item;
      map[item.XCloudTitleId.toUpperCase()] = item;
    }
  });
  return map;
};

// Resolve Xbox gamertag across tokens and cache
export const resolveXboxGamertag = (
  fetchedGamertag: string,
  profile: any,
  webToken: any,
  streamingTokens: any,
): string => {
  if (fetchedGamertag) {
    return fetchedGamertag;
  }
  if (profile?.Gamertag) {
    return profile.Gamertag;
  }
  if (profile?.gamertag) {
    return profile.gamertag;
  }

  const cachedGtg = storage.getString('user.gamertag');
  if (cachedGtg) {
    return cachedGtg;
  }

  const curWebToken = webToken?.data ? webToken : getWebToken();
  const webGtg = curWebToken?.data?.DisplayClaims?.xui?.[0]?.gtg;
  if (webGtg) {
    return webGtg;
  }

  try {
    const tokenStore = new TokenStore();
    tokenStore.load();
    const sisu = tokenStore.getSisuToken();
    const sisuGtg =
      sisu?.getGamertag?.() ||
      sisu?.data?.AuthorizationToken?.DisplayClaims?.xui?.[0]?.gtg;
    if (sisuGtg) {
      return sisuGtg;
    }
  } catch { }

  if (streamingTokens?.xHomeToken?.getGamertag) {
    const gt = streamingTokens.xHomeToken.getGamertag();
    if (gt) {
      return gt;
    }
  }
  if (streamingTokens?.xCloudToken?.getGamertag) {
    const gt = streamingTokens.xCloudToken.getGamertag();
    if (gt) {
      return gt;
    }
  }

  return 'Xbox Gamer';
};

export type NormalizedCloudTier = 'Free' | 'Essential' | 'Premium' | 'Ultimate';

export type TimerResetFrequency =
  | 'unknown'
  | 'never'
  | 'daily'
  | 'weekly'
  | 'monthly';

export type ServerCloudPlaytimeStatus =
  | 'unknown'
  | 'unlimited'
  | 'remaining'
  | 'exhausted'
  | 'ad_supported';

export type ServerCloudPlaytimeSnapshot = {
  source: 'server';
  status: ServerCloudPlaytimeStatus;
  tier: NormalizedCloudTier;
  totalRemainingSeconds: number;
  periodicRemainingSeconds: number;
  periodicMaxSeconds: number;
  purchasedRemainingSeconds: number;
  purchasedMaxSeconds: number;
  adSupportedRemainingSeconds: number;
  adSupportedMaxSeconds: number;
  resetFrequency: TimerResetFrequency;
  nextResetAtMs: number;
  lastUpdatedMs: number;
  fetchedAtMs: number;
};

export const CLOUD_FREE_SESSION_LIMIT_SECONDS = 30 * 60;

const CLOUD_PLAYTIME_SNAPSHOT_PREFIX = 'cloud.playtime.server_snapshot.';

export const normalizeCloudTier = (tier?: string): NormalizedCloudTier => {
  const normalized = String(tier || '').trim().toLowerCase();
  if (
    normalized === 'ultimate' ||
    normalized === 'xgpu' ||
    normalized === 'gpultimate' ||
    normalized === 'xgpultimate'
  ) {
    return 'Ultimate';
  }
  if (
    normalized === 'premium' ||
    normalized === 'standard' ||
    normalized === 'gppremium' ||
    normalized === 'xgppremium' ||
    normalized === 'gpstandard' ||
    normalized === 'xgpstandard'
  ) {
    return 'Premium';
  }
  if (
    normalized === 'essential' ||
    normalized === 'core' ||
    normalized === 'gpessential' ||
    normalized === 'xgpessential' ||
    normalized === 'gpcore' ||
    normalized === 'xgpcore'
  ) {
    return 'Essential';
  }
  return 'Free';
};

export const resolveCloudQuotaUserKey = (userKey?: string): string => {
  const raw =
    userKey ||
    storage.getString('user.account_tier_owner') ||
    storage.getString('user.gamertag') ||
    'default';
  return String(raw).trim() || 'default';
};

export const resolveEffectiveAccountTier = (
  accountTier?: string,
  userKey?: string,
): NormalizedCloudTier => {
  const owner =
    userKey ||
    storage.getString('user.account_tier_owner') ||
    storage.getString('user.gamertag') ||
    '';
  const rawTier = (
    accountTier ||
    (owner ? getCachedAccountTier(owner) : '') ||
    storage.getString('user.account_tier') ||
    'Free'
  ).trim();
  return normalizeCloudTier(rawTier);
};

export const saveServerCloudPlaytimeSnapshot = (
  snapshot: ServerCloudPlaytimeSnapshot,
  userKey?: string,
): void => {
  const safeKey = resolveCloudQuotaUserKey(userKey);
  storage.set(
    `${CLOUD_PLAYTIME_SNAPSHOT_PREFIX}${safeKey}`,
    JSON.stringify(snapshot),
  );
};

export const getServerCloudPlaytimeSnapshot = (
  userKey?: string,
): ServerCloudPlaytimeSnapshot | null => {
  const safeKey = resolveCloudQuotaUserKey(userKey);
  try {
    const raw = storage.getString(
      `${CLOUD_PLAYTIME_SNAPSHOT_PREFIX}${safeKey}`,
    );
    if (!raw) {
      return null;
    }
    const parsed = JSON.parse(raw) as ServerCloudPlaytimeSnapshot;
    if (parsed && parsed.source === 'server' && typeof parsed.status === 'string') {
      return parsed;
    }
  } catch { }
  return null;
};

export const commitCloudPlaytimeDelta = (params: {
  streamType?: string;
  userKey?: string;
  tier?: string;
  deltaSeconds: number;
}): ServerCloudPlaytimeSnapshot | null => {
  if (params.streamType !== 'cloud') {
    return null;
  }
  const delta = Math.floor(params.deltaSeconds);
  if (!Number.isFinite(delta) || delta <= 0) {
    return getServerCloudPlaytimeSnapshot(params.userKey);
  }

  const snapshot = getServerCloudPlaytimeSnapshot(params.userKey);
  if (!snapshot || snapshot.status !== 'remaining') {
    return snapshot;
  }

  const usedFromPeriodic = Math.min(
    Math.max(0, snapshot.periodicRemainingSeconds),
    delta,
  );
  const overflowToPurchased = Math.max(0, delta - usedFromPeriodic);
  const nextPeriodic = Math.max(
    0,
    snapshot.periodicRemainingSeconds - usedFromPeriodic,
  );
  const nextPurchased = Math.max(
    0,
    snapshot.purchasedRemainingSeconds - overflowToPurchased,
  );
  const nextTotal = nextPeriodic + nextPurchased;

  const updated: ServerCloudPlaytimeSnapshot = {
    ...snapshot,
    periodicRemainingSeconds: nextPeriodic,
    purchasedRemainingSeconds: nextPurchased,
    totalRemainingSeconds: nextTotal,
    status: nextTotal > 0 ? 'remaining' : 'exhausted',
  };
  saveServerCloudPlaytimeSnapshot(updated, params.userKey);
  return updated;
};

export const formatRemainingPlaytimeShort = (seconds: number): string => {
  const safe = Math.max(0, Math.floor(seconds));
  if (safe <= 0) {
    return '0m';
  }
  const totalMinutes = Math.ceil(safe / 60);
  const hours = Math.floor(totalMinutes / 60);
  const minutes = totalMinutes % 60;
  if (hours > 0) {
    return minutes > 0 ? `${hours}h${minutes}m` : `${hours}h`;
  }
  return `${minutes}m`;
};

export const getCloudSessionTimeLimitSeconds = (params: {
  streamType?: string;
  accountTier?: string;
  userKey?: string;
  titleItem?: any;
  serverLimitSeconds?: number;
  elapsedSeconds?: number;
}): number => {
  if (params.streamType !== 'cloud') {
    return 0;
  }
  if (
    typeof params.serverLimitSeconds === 'number' &&
    params.serverLimitSeconds > 0
  ) {
    return params.serverLimitSeconds;
  }

  const alreadyElapsed =
    typeof params.elapsedSeconds === 'number' && params.elapsedSeconds > 0
      ? Math.floor(params.elapsedSeconds)
      : 0;

  const snapshot = getServerCloudPlaytimeSnapshot(params.userKey);
  if (snapshot) {
    if (snapshot.status === 'unlimited') {
      return 0;
    }
    if (snapshot.status === 'remaining' && snapshot.totalRemainingSeconds > 0) {
      return alreadyElapsed + snapshot.totalRemainingSeconds;
    }
    if (
      snapshot.status === 'exhausted' ||
      snapshot.status === 'ad_supported'
    ) {
      return snapshot.adSupportedRemainingSeconds > 0
        ? snapshot.adSupportedRemainingSeconds
        : CLOUD_FREE_SESSION_LIMIT_SECONDS;
    }
  }

  const effectiveTier = resolveEffectiveAccountTier(
    params.accountTier,
    params.userKey,
  );
  if (effectiveTier === 'Free') {
    return CLOUD_FREE_SESSION_LIMIT_SECONDS;
  }

  return 0;
};

const ACTIVE_STREAM_SESSION_PREFIX = 'stream.active_session.';

export type ActiveStreamSessionMeta = {
  sessionId: string;
  streamType: string;
  createdAt: number;
  lastActiveAt: number;
  limitSeconds?: number;
};

export const getActiveStreamStartTime = (
  streamType?: string,
  sessionId?: string,
): number => {
  if (!sessionId) {
    return 0;
  }

  try {
    const raw = storage.getString(`${ACTIVE_STREAM_SESSION_PREFIX}${sessionId}`);
    if (raw) {
      const data = JSON.parse(raw) as ActiveStreamSessionMeta;
      if (
        data &&
        typeof data.createdAt === 'number' &&
        data.createdAt > 0
      ) {
        const lastActive = data.lastActiveAt || data.createdAt;
        if (Date.now() - lastActive < 15 * 60 * 1000) {
          return data.createdAt;
        }
        storage.delete(`${ACTIVE_STREAM_SESSION_PREFIX}${sessionId}`);
      }
    }
  } catch { }

  return 0;
};

export const saveActiveStreamStartTime = (
  streamType?: string,
  sessionId?: string,
  createdAt: number = Date.now(),
  limitSeconds?: number,
): void => {
  if (!sessionId) {
    return;
  }
  const meta: ActiveStreamSessionMeta = {
    sessionId,
    streamType: streamType || 'cloud',
    createdAt,
    lastActiveAt: Date.now(),
    limitSeconds,
  };
  storage.set(
    `${ACTIVE_STREAM_SESSION_PREFIX}${sessionId}`,
    JSON.stringify(meta),
  );
};

export const clearActiveStreamStartTime = (sessionId?: string): void => {
  if (!sessionId) {
    return;
  }
  storage.delete(`${ACTIVE_STREAM_SESSION_PREFIX}${sessionId}`);
};

let sharedTitleCollator: Intl.Collator | null | undefined;

export const compareTitleStrings = (a: string, b: string): number => {
  if (sharedTitleCollator === undefined) {
    try {
      sharedTitleCollator =
        typeof Intl !== 'undefined' && typeof Intl.Collator === 'function'
          ? new Intl.Collator()
          : null;
    } catch {
      sharedTitleCollator = null;
    }
  }
  if (sharedTitleCollator) {
    return sharedTitleCollator.compare(a, b);
  }
  return a < b ? -1 : a > b ? 1 : 0;
};


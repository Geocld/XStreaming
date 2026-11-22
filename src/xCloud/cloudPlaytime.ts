import axios from 'axios';
import {NativeModules} from 'react-native';
import {debugFactory} from '../utils/debug';
import Xal from '../xal';
import Msal from '../xal/msal';
import TokenStore from '../xal/tokenstore';
import {
  CLOUD_FREE_SESSION_LIMIT_SECONDS,
  NormalizedCloudTier,
  ServerCloudPlaytimeSnapshot,
  TimerResetFrequency,
  normalizeCloudTier,
  saveServerCloudPlaytimeSnapshot,
} from '../utils/xcloud';

const log = debugFactory('xCloud/cloudPlaytime.ts');

const CONTENT_ACCESS_BASE_URL = 'https://contentaccess.exp.xboxservices.com';
const CONTENT_ACCESS_RELYING_PARTY = 'http://mp.microsoft.com/';
const XSTS_AUTHORIZE_URL = 'https://xsts.auth.xboxlive.com/xsts/authorize';
const PLAY_XBOX_APP_NAME = 'Play Xbox';
const PLAY_XBOX_APP_VERSION = 'main-1.0.2611.1623';

interface XalManagerModule {
  init?: () => void;
  sign?: (url: string, authorizationToken: string, postData: string) => string;
}

const {XalManager} = NativeModules as {XalManager?: XalManagerModule};

const ALPHA3_TO_ALPHA2_MARKET: Record<string, string> = {
  USA: 'US',
  KOR: 'KR',
  JPN: 'JP',
  GBR: 'GB',
  DEU: 'DE',
  FRA: 'FR',
  ESP: 'ES',
  ITA: 'IT',
  BRA: 'BR',
  MEX: 'MX',
  CAN: 'CA',
  AUS: 'AU',
  NZL: 'NZ',
  IDN: 'ID',
  SGP: 'SG',
  MYS: 'MY',
  THA: 'TH',
  PHL: 'PH',
  VNM: 'VN',
  TWN: 'TW',
  HKG: 'HK',
  IND: 'IN',
  NLD: 'NL',
  POL: 'PL',
  SWE: 'SE',
  NOR: 'NO',
  DNK: 'DK',
  FIN: 'FI',
  CHE: 'CH',
  AUT: 'AT',
  BEL: 'BE',
  PRT: 'PT',
  IRL: 'IE',
  CZE: 'CZ',
  HUN: 'HU',
  ARG: 'AR',
  CHL: 'CL',
  COL: 'CO',
  ZAF: 'ZA',
  TUR: 'TR',
  SAU: 'SA',
  ARE: 'AE',
};

export const normalizeStoreMarket = (rawMarket?: string): string => {
  const cleaned = String(rawMarket || '').trim();
  if (!cleaned) {
    return 'US';
  }
  const upper = cleaned.toUpperCase();
  if (/^[A-Z]{2}$/.test(upper)) {
    return upper;
  }
  if (ALPHA3_TO_ALPHA2_MARKET[upper]) {
    return ALPHA3_TO_ALPHA2_MARKET[upper];
  }
  const parts = upper.split(/[-_]/).filter(Boolean);
  if (parts.length >= 2) {
    const regionPart = parts[parts.length - 1];
    if (/^[A-Z]{2}$/.test(regionPart)) {
      return regionPart;
    }
    if (ALPHA3_TO_ALPHA2_MARKET[regionPart]) {
      return ALPHA3_TO_ALPHA2_MARKET[regionPart];
    }
  }
  return 'US';
};

const CV_CHARS =
  'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';

export const generateCorrelationVector = (): string => {
  let seed = '';
  for (let i = 0; i < 22; i++) {
    seed += CV_CHARS[Math.floor(Math.random() * CV_CHARS.length)];
  }
  return `${seed}.1`;
};

const GAME_PASS_PRODUCT_TIER_PRIORITY: Array<{
  productId: string;
  tier: NormalizedCloudTier;
}> = [
  {productId: 'CFQ7TTC0KHS0', tier: 'Ultimate'},
  {productId: 'CFQ7TTC0P85B', tier: 'Premium'},
  {productId: 'CFQ7TTC0K5DJ', tier: 'Essential'},
];

const PASS_STATUS_ACTIVE = 0;

export interface DecodedStreamingGameplayData {
  streamingProgram: number;
  remainingGameplayTimeInSeconds: number;
  remainingGameplayTimeLastUpdatedMs: number;
  maxGameplayTimeInSeconds: number;
  timerResetFrequency: TimerResetFrequency;
}

export interface DecodedStreamingProgramData {
  periodicAdFreeStreamingGameplayTime: DecodedStreamingGameplayData | null;
  persistentAdFreeStreamingGameplayTime: DecodedStreamingGameplayData | null;
  adSupportedStreamingGameplayTime: DecodedStreamingGameplayData | null;
}

export interface DecodedPassData {
  passStatus: number;
  acquiredDateMs: number;
  endDateMs: number;
  isAutoRenew: boolean;
  isIndirectCustomer: boolean;
}

export interface DecodedContentAccessResponse {
  passesByPuid: Record<string, Record<string, DecodedPassData>>;
  accountLevelStreamingProgramDataByPuid: Record<
    string,
    DecodedStreamingProgramData
  >;
}

class ProtoReader {
  private buf: Uint8Array;
  public pos: number;
  public len: number;

  constructor(data: Uint8Array, start = 0, end?: number) {
    this.buf = data;
    this.pos = start;
    this.len = end !== undefined ? Math.min(end, data.length) : data.length;
  }

  // Uses two 32-bit words instead of BigInt for Hermes compatibility.
  readVarint64(): {lo: number; hi: number} {
    let lo = 0;
    let hi = 0;
    let shift = 0;
    while (this.pos < this.len) {
      const byte = this.buf[this.pos++];
      const low7 = byte & 0x7f;
      if (shift < 28) {
        lo |= low7 << shift;
      } else if (shift === 28) {
        lo |= (low7 & 0x0f) << 28;
        hi |= low7 >>> 4;
      } else if (shift < 64) {
        hi |= low7 << (shift - 32);
      } else {
        throw new Error('Malformed protobuf varint');
      }
      if ((byte & 0x80) === 0) {
        return {lo: lo >>> 0, hi: hi >>> 0};
      }
      shift += 7;
    }
    throw new Error('Unexpected EOF reading protobuf varint');
  }

  readUint32(): number {
    return this.readVarint64().lo >>> 0;
  }

  readInt32(): number {
    return this.readVarint64().lo | 0;
  }

  readInt64Number(): number {
    const {lo, hi} = this.readVarint64();
    if (hi & 0x80000000) {
      const invLo = ~lo >>> 0;
      const invHi = ~hi >>> 0;
      return -(invHi * 4294967296 + invLo + 1);
    }
    return hi * 4294967296 + lo;
  }

  readBool(): boolean {
    const {lo, hi} = this.readVarint64();
    return lo !== 0 || hi !== 0;
  }

  readBytes(): Uint8Array {
    const length = this.readUint32();
    const start = this.pos;
    const end = start + length;
    if (end > this.len) {
      throw new Error('Protobuf length-delimited field exceeds buffer');
    }
    this.pos = end;
    return this.buf.subarray(start, end);
  }

  readString(): string {
    const bytes = this.readBytes();
    let out = '';
    let i = 0;
    while (i < bytes.length) {
      const b0 = bytes[i++];
      if (b0 < 0x80) {
        out += String.fromCharCode(b0);
      } else if ((b0 & 0xe0) === 0xc0 && i < bytes.length) {
        const b1 = bytes[i++];
        out += String.fromCharCode(((b0 & 0x1f) << 6) | (b1 & 0x3f));
      } else if ((b0 & 0xf0) === 0xe0 && i + 1 < bytes.length) {
        const b1 = bytes[i++];
        const b2 = bytes[i++];
        out += String.fromCharCode(
          ((b0 & 0x0f) << 12) | ((b1 & 0x3f) << 6) | (b2 & 0x3f),
        );
      } else if ((b0 & 0xf8) === 0xf0 && i + 2 < bytes.length) {
        const b1 = bytes[i++];
        const b2 = bytes[i++];
        const b3 = bytes[i++];
        const cp =
          (((b0 & 0x07) << 18) |
            ((b1 & 0x3f) << 12) |
            ((b2 & 0x3f) << 6) |
            (b3 & 0x3f)) -
          0x10000;
        out += String.fromCharCode(0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff));
      }
    }
    return out;
  }

  skip(wireType: number): void {
    switch (wireType) {
      case 0:
        this.readVarint64();
        break;
      case 1:
        this.pos = Math.min(this.len, this.pos + 8);
        break;
      case 2: {
        // Read length before referencing this.pos.
        const byteLength = this.readUint32();
        this.pos = Math.min(this.len, this.pos + byteLength);
        break;
      }
      case 5:
        this.pos = Math.min(this.len, this.pos + 4);
        break;
      default:
        throw new Error(`Unsupported protobuf wire type: ${wireType}`);
    }
  }
}

const mapTimerResetFrequency = (code: number): TimerResetFrequency => {
  switch (code) {
    case 1:
      return 'never';
    case 2:
      return 'daily';
    case 3:
      return 'weekly';
    case 4:
      return 'monthly';
    default:
      return 'unknown';
  }
};

const decodeStreamingGameplayData = (
  bytes: Uint8Array,
): DecodedStreamingGameplayData => {
  const reader = new ProtoReader(bytes);
  let streamingProgram = 0;
  let remainingGameplayTimeInSeconds = 0;
  let remainingGameplayTimeLastUpdatedMs = 0;
  let maxGameplayTimeInSeconds = 0;
  let timerResetFrequency: TimerResetFrequency = 'unknown';

  while (reader.pos < reader.len) {
    const tag = reader.readUint32();
    const field = tag >>> 3;
    const wire = tag & 7;
    switch (field) {
      case 1:
        streamingProgram = reader.readInt32();
        break;
      case 2:
        remainingGameplayTimeInSeconds = reader.readInt32();
        break;
      case 3: {
        const epochSec = reader.readInt64Number();
        remainingGameplayTimeLastUpdatedMs =
          epochSec > 0 ? epochSec * 1000 : 0;
        break;
      }
      case 4:
        maxGameplayTimeInSeconds = reader.readInt32();
        break;
      case 5:
        timerResetFrequency = mapTimerResetFrequency(reader.readInt32());
        break;
      default:
        reader.skip(wire);
        break;
    }
  }

  return {
    streamingProgram,
    remainingGameplayTimeInSeconds,
    remainingGameplayTimeLastUpdatedMs,
    maxGameplayTimeInSeconds,
    timerResetFrequency,
  };
};

const decodeStreamingProgramData = (
  bytes: Uint8Array,
): DecodedStreamingProgramData => {
  const reader = new ProtoReader(bytes);
  let periodicAdFreeStreamingGameplayTime: DecodedStreamingGameplayData | null =
    null;
  let persistentAdFreeStreamingGameplayTime: DecodedStreamingGameplayData | null =
    null;
  let adSupportedStreamingGameplayTime: DecodedStreamingGameplayData | null =
    null;

  while (reader.pos < reader.len) {
    const tag = reader.readUint32();
    const field = tag >>> 3;
    const wire = tag & 7;
    switch (field) {
      case 2:
        periodicAdFreeStreamingGameplayTime = decodeStreamingGameplayData(
          reader.readBytes(),
        );
        break;
      case 3:
        persistentAdFreeStreamingGameplayTime = decodeStreamingGameplayData(
          reader.readBytes(),
        );
        break;
      case 4:
        adSupportedStreamingGameplayTime = decodeStreamingGameplayData(
          reader.readBytes(),
        );
        break;
      default:
        reader.skip(wire);
        break;
    }
  }

  return {
    periodicAdFreeStreamingGameplayTime,
    persistentAdFreeStreamingGameplayTime,
    adSupportedStreamingGameplayTime,
  };
};

const decodePassData = (bytes: Uint8Array): DecodedPassData => {
  const reader = new ProtoReader(bytes);
  let passStatus = 0;
  let acquiredDateMs = 0;
  let endDateMs = 0;
  let isAutoRenew = false;
  let isIndirectCustomer = false;

  while (reader.pos < reader.len) {
    const tag = reader.readUint32();
    const field = tag >>> 3;
    const wire = tag & 7;
    switch (field) {
      case 1:
        passStatus = reader.readInt32();
        break;
      case 2: {
        const sec = reader.readInt64Number();
        acquiredDateMs = sec > 0 ? sec * 1000 : 0;
        break;
      }
      case 3: {
        const sec = reader.readInt64Number();
        endDateMs = sec > 0 ? sec * 1000 : 0;
        break;
      }
      case 4:
        isAutoRenew = reader.readBool();
        break;
      case 5:
        isIndirectCustomer = reader.readBool();
        break;
      default:
        reader.skip(wire);
        break;
    }
  }

  return {
    passStatus,
    acquiredDateMs,
    endDateMs,
    isAutoRenew,
    isIndirectCustomer,
  };
};

const decodeUserPassData = (
  bytes: Uint8Array,
): Record<string, DecodedPassData> => {
  const reader = new ProtoReader(bytes);
  const map: Record<string, DecodedPassData> = {};

  while (reader.pos < reader.len) {
    const tag = reader.readUint32();
    const field = tag >>> 3;
    const wire = tag & 7;
    if (field === 1 && wire === 2) {
      const entry = new ProtoReader(reader.readBytes());
      let key = '';
      let value: DecodedPassData | null = null;
      while (entry.pos < entry.len) {
        const eTag = entry.readUint32();
        const eField = eTag >>> 3;
        const eWire = eTag & 7;
        if (eField === 1 && eWire === 2) {
          key = entry.readString();
        } else if (eField === 2 && eWire === 2) {
          value = decodePassData(entry.readBytes());
        } else {
          entry.skip(eWire);
        }
      }
      if (key && key !== '__proto__' && value) {
        map[key] = value;
      }
    } else {
      reader.skip(wire);
    }
  }

  return map;
};

export const decodeContentAccessAllV1Response = (
  data: Uint8Array,
): DecodedContentAccessResponse => {
  const reader = new ProtoReader(data);
  const passesByPuid: Record<string, Record<string, DecodedPassData>> = {};
  const accountLevelStreamingProgramDataByPuid: Record<
    string,
    DecodedStreamingProgramData
  > = {};

  while (reader.pos < reader.len) {
    const tag = reader.readUint32();
    const field = tag >>> 3;
    const wire = tag & 7;

    if (field === 1 && wire === 2) {
      const entry = new ProtoReader(reader.readBytes());
      let puid = '';
      let passMap: Record<string, DecodedPassData> | null = null;
      while (entry.pos < entry.len) {
        const eTag = entry.readUint32();
        const eField = eTag >>> 3;
        const eWire = eTag & 7;
        if (eField === 1 && eWire === 2) {
          puid = entry.readString();
        } else if (eField === 2 && eWire === 2) {
          passMap = decodeUserPassData(entry.readBytes());
        } else {
          entry.skip(eWire);
        }
      }
      if (puid && puid !== '__proto__' && passMap) {
        passesByPuid[puid] = passMap;
      }
    } else if (field === 3 && wire === 2) {
      const entry = new ProtoReader(reader.readBytes());
      let puid = '';
      let progData: DecodedStreamingProgramData | null = null;
      while (entry.pos < entry.len) {
        const eTag = entry.readUint32();
        const eField = eTag >>> 3;
        const eWire = eTag & 7;
        if (eField === 1 && eWire === 2) {
          puid = entry.readString();
        } else if (eField === 2 && eWire === 2) {
          progData = decodeStreamingProgramData(entry.readBytes());
        } else {
          entry.skip(eWire);
        }
      }
      if (puid && puid !== '__proto__' && progData) {
        accountLevelStreamingProgramDataByPuid[puid] = progData;
      }
    } else {
      reader.skip(wire);
    }
  }

  return {
    passesByPuid,
    accountLevelStreamingProgramDataByPuid,
  };
};

export const computeNextResetTimestampMs = (
  frequency: TimerResetFrequency,
  now: Date = new Date(),
): number => {
  const utcDayStart = Date.UTC(
    now.getUTCFullYear(),
    now.getUTCMonth(),
    now.getUTCDate(),
  );
  const DAY_MS = 24 * 60 * 60 * 1000;
  switch (frequency) {
    case 'daily':
      return utcDayStart + DAY_MS;
    case 'weekly': {
      const daysUntilMonday = (1 - now.getUTCDay() + 7) % 7 || 7;
      return utcDayStart + daysUntilMonday * DAY_MS;
    }
    case 'monthly':
      return Date.UTC(now.getUTCFullYear(), now.getUTCMonth() + 1, 1);
    default:
      return 0;
  }
};

export const detectTierFromContentAccess = (
  decoded: DecodedContentAccessResponse,
  nowMs: number = Date.now(),
): NormalizedCloudTier | null => {
  const passMaps = Object.values(decoded.passesByPuid);
  if (passMaps.length === 0) {
    return null;
  }
  for (const item of GAME_PASS_PRODUCT_TIER_PRIORITY) {
    for (const passMap of passMaps) {
      const pass =
        passMap[item.productId] ||
        passMap[item.productId.toLowerCase()] ||
        passMap[item.productId.toUpperCase()];
      if (!pass || pass.passStatus !== PASS_STATUS_ACTIVE) {
        continue;
      }
      if (pass.endDateMs > 0 && pass.endDateMs <= nowMs) {
        continue;
      }
      return item.tier;
    }
  }
  return 'Free';
};

export const buildSnapshotFromContentAccess = (
  decoded: DecodedContentAccessResponse,
  fallbackTier?: string,
  now: Date = new Date(),
): ServerCloudPlaytimeSnapshot => {
  const detectedTier = detectTierFromContentAccess(decoded, now.getTime());
  const tier = detectedTier || normalizeCloudTier(fallbackTier);

  const entries = Object.values(
    decoded.accountLevelStreamingProgramDataByPuid,
  );
  const accountData =
    entries.find(
      e =>
        e &&
        (e.periodicAdFreeStreamingGameplayTime ||
          e.persistentAdFreeStreamingGameplayTime ||
          e.adSupportedStreamingGameplayTime),
    ) || entries[0];

  const periodic = accountData?.periodicAdFreeStreamingGameplayTime;
  const persistent = accountData?.persistentAdFreeStreamingGameplayTime;
  const adSupported = accountData?.adSupportedStreamingGameplayTime;

  const periodicRem = periodic?.remainingGameplayTimeInSeconds ?? 0;
  const periodicMax = periodic?.maxGameplayTimeInSeconds ?? 0;
  const purchasedRem = persistent?.remainingGameplayTimeInSeconds ?? 0;
  const purchasedMax = persistent?.maxGameplayTimeInSeconds ?? 0;
  const adSupportedRem = adSupported?.remainingGameplayTimeInSeconds ?? -1;
  const adSupportedMax = adSupported?.maxGameplayTimeInSeconds ?? -1;

  const resetFrequency: TimerResetFrequency =
    periodic?.timerResetFrequency || 'unknown';
  const lastUpdatedMs = Math.max(
    periodic?.remainingGameplayTimeLastUpdatedMs || 0,
    persistent?.remainingGameplayTimeLastUpdatedMs || 0,
  );

  // -1 indicates unlimited; values below -1 are invalid.
  const adFreeValues = [periodicRem, periodicMax, purchasedRem, purchasedMax];
  const hasInvalid = adFreeValues.some(v => !Number.isFinite(v) || v < -1);
  const isUnlimited =
    !hasInvalid &&
    (periodic !== null || persistent !== null) &&
    adFreeValues.includes(-1);

  if (hasInvalid || (!accountData && tier !== 'Free')) {
    return {
      source: 'server',
      status: tier === 'Free' ? 'ad_supported' : 'unknown',
      tier,
      totalRemainingSeconds: 0,
      periodicRemainingSeconds: 0,
      periodicMaxSeconds: 0,
      purchasedRemainingSeconds: 0,
      purchasedMaxSeconds: 0,
      adSupportedRemainingSeconds:
        adSupportedRem > 0 ? adSupportedRem : CLOUD_FREE_SESSION_LIMIT_SECONDS,
      adSupportedMaxSeconds:
        adSupportedMax > 0 ? adSupportedMax : CLOUD_FREE_SESSION_LIMIT_SECONDS,
      resetFrequency,
      nextResetAtMs: computeNextResetTimestampMs(resetFrequency, now),
      lastUpdatedMs,
      fetchedAtMs: now.getTime(),
    };
  }

  if (isUnlimited) {
    return {
      source: 'server',
      status: 'unlimited',
      tier,
      totalRemainingSeconds: -1,
      periodicRemainingSeconds: periodicRem,
      periodicMaxSeconds: periodicMax,
      purchasedRemainingSeconds: purchasedRem,
      purchasedMaxSeconds: purchasedMax,
      adSupportedRemainingSeconds:
        adSupportedRem > 0 ? adSupportedRem : CLOUD_FREE_SESSION_LIMIT_SECONDS,
      adSupportedMaxSeconds:
        adSupportedMax > 0 ? adSupportedMax : CLOUD_FREE_SESSION_LIMIT_SECONDS,
      resetFrequency,
      nextResetAtMs: computeNextResetTimestampMs(resetFrequency, now),
      lastUpdatedMs,
      fetchedAtMs: now.getTime(),
    };
  }

  const safePeriodicRem = Math.max(0, periodicRem);
  const safePeriodicMax = Math.max(0, periodicMax);
  const safePurchasedRem = Math.max(0, purchasedRem);
  const safePurchasedMax = Math.max(0, purchasedMax);
  const totalRemainingSeconds = safePeriodicRem + safePurchasedRem;

  let status: ServerCloudPlaytimeSnapshot['status'];
  if (totalRemainingSeconds > 0) {
    status = 'remaining';
  } else if (safePeriodicMax > 0 || safePurchasedMax > 0 || tier !== 'Free') {
    status = 'exhausted';
  } else {
    status = 'ad_supported';
  }

  return {
    source: 'server',
    status,
    tier,
    totalRemainingSeconds,
    periodicRemainingSeconds: safePeriodicRem,
    periodicMaxSeconds: safePeriodicMax,
    purchasedRemainingSeconds: safePurchasedRem,
    purchasedMaxSeconds: safePurchasedMax,
    adSupportedRemainingSeconds:
      adSupportedRem > 0 ? adSupportedRem : CLOUD_FREE_SESSION_LIMIT_SECONDS,
    adSupportedMaxSeconds:
      adSupportedMax > 0 ? adSupportedMax : CLOUD_FREE_SESSION_LIMIT_SECONDS,
    resetFrequency,
    nextResetAtMs: computeNextResetTimestampMs(resetFrequency, now),
    lastUpdatedMs,
    fetchedAtMs: now.getTime(),
  };
};

const getXblAuthorization = (tokenData: any): string => {
  const data = tokenData?.data ?? tokenData;
  const uhs = data?.DisplayClaims?.xui?.[0]?.uhs;
  const token = data?.Token;
  if (!uhs || !token) {
    return '';
  }
  return `XBL3.0 x=${uhs};${token}`;
};

const decodeErrorBody = (data: any): string => {
  if (!data) {
    return '';
  }
  if (typeof data === 'string') {
    return data.slice(0, 180);
  }
  try {
    if (data instanceof ArrayBuffer || ArrayBuffer.isView(data)) {
      const bytes =
        data instanceof Uint8Array
          ? data
          : new Uint8Array(
              data instanceof ArrayBuffer ? data : data.buffer,
            );
      let str = '';
      for (let i = 0; i < Math.min(bytes.length, 180); i++) {
        str += String.fromCharCode(bytes[i]);
      }
      return str.trim();
    }
    return JSON.stringify(data).slice(0, 180);
  } catch {
    return '';
  }
};

const formatAxiosStageError = (stage: string, err: any): Error => {
  const status = err?.response?.status;
  const xErr = err?.response?.headers?.['x-err'] || err?.response?.headers?.['X-Err'];
  const body = decodeErrorBody(err?.response?.data);
  const parts = [`[${stage}]`];
  if (status) {
    parts.push(`HTTP ${status}`);
  } else if (err?.message) {
    parts.push(err.message);
  }
  if (xErr) {
    parts.push(`X-Err=${xErr}`);
  }
  if (body) {
    parts.push(body);
  }
  return new Error(parts.join(' '));
};

const requestXalXstsToken = async (
  sisuToken: any,
  relyingParty: string,
  includeDeviceAndTitle: boolean,
): Promise<string> => {
  const userTokenValue = sisuToken?.data?.UserToken?.Token;
  if (!userTokenValue) {
    throw new Error('[XSTS] Missing SISU UserToken');
  }

  const properties: Record<string, any> = {
    SandboxId: 'RETAIL',
    UserTokens: [userTokenValue],
  };

  if (includeDeviceAndTitle) {
    if (sisuToken?.data?.DeviceToken) {
      properties.DeviceToken = sisuToken.data.DeviceToken;
    }
    if (sisuToken?.data?.TitleToken?.Token) {
      properties.TitleToken = sisuToken.data.TitleToken.Token;
    }
  }

  const payload = {
    Properties: properties,
    RelyingParty: relyingParty,
    TokenType: 'JWT',
  };
  const body = JSON.stringify(payload);
  const headers: Record<string, string> = {
    'x-xbl-contract-version': '1',
    'Content-Type': 'application/json',
    'Cache-Control': 'no-store, must-revalidate, no-cache',
  };

  if (XalManager?.sign) {
    XalManager.init?.();
    const sig = XalManager.sign(XSTS_AUTHORIZE_URL, '', body);
    if (sig) {
      headers.Signature = sig;
    }
  }

  const res = await axios.post(XSTS_AUTHORIZE_URL, body, {
    headers,
    timeout: 15000,
  });
  const auth = getXblAuthorization(res.data);
  if (!auth) {
    throw new Error('[XSTS] Empty XBL3.0 authorization from XAL XSTS');
  }
  return auth;
};

const acquireXalCasAuth = async (
  tokenStore: TokenStore,
  sisuToken: any,
): Promise<string> => {
  const xal = new Xal();
  const activeSisuToken =
    sisuToken.getSecondsValid() > 60
      ? sisuToken
      : (await xal.refreshTokens(tokenStore)).sisuToken;

  try {
    return await requestXalXstsToken(
      activeSisuToken,
      CONTENT_ACCESS_RELYING_PARTY,
      false,
    );
  } catch (err1: any) {
    log.warn(
      '[CloudPlaytime] XAL XSTS (UserTokens-only) failed, retrying with Device+Title:',
      err1?.response?.status || err1?.message,
    );
    return await requestXalXstsToken(
      activeSisuToken,
      CONTENT_ACCESS_RELYING_PARTY,
      true,
    );
  }
};

const acquireMsalCasAuth = async (
  tokenStore: TokenStore,
  userToken: any,
  sisuToken: any,
): Promise<string> => {
  if (userToken.getSecondsValid() <= 60) {
    if (sisuToken) {
      await new Xal().refreshTokens(tokenStore);
    } else {
      await new Msal(tokenStore).refreshUserToken();
    }
  }
  const msal = new Msal(tokenStore);
  const xstsAuthToken = await msal.doXstsAuthentication();
  const xstsTokenValue = xstsAuthToken?.data?.Token;
  if (!xstsTokenValue) {
    throw new Error('[XSTS] Missing MSAL XSTS auth token');
  }
  const casToken = await msal.doXstsAuthorization(
    xstsTokenValue,
    CONTENT_ACCESS_RELYING_PARTY,
  );
  const authorization = getXblAuthorization(casToken);
  if (!authorization) {
    throw new Error('[XSTS] Empty XBL3.0 authorization from MSAL XSTS');
  }
  return authorization;
};

const getContentAccessAuthorization = async (): Promise<string> => {
  const tokenStore = new TokenStore();
  tokenStore.load();

  const authMethod = tokenStore.getAuthenticationMethod();
  const userToken = tokenStore.getUserToken();
  const sisuToken = tokenStore.getSisuToken();
  let lastError: any = null;

  if (authMethod === 'xal' && sisuToken) {
    try {
      return await acquireXalCasAuth(tokenStore, sisuToken);
    } catch (error) {
      lastError = error;
      log.warn('[CloudPlaytime] XAL CAS auth failed:', error);
    }
    if (userToken) {
      try {
        return await acquireMsalCasAuth(tokenStore, userToken, sisuToken);
      } catch (error) {
        lastError = error;
        log.warn('[CloudPlaytime] MSAL fallback CAS auth failed:', error);
      }
    }
  } else {
    if (userToken) {
      try {
        return await acquireMsalCasAuth(tokenStore, userToken, sisuToken);
      } catch (error) {
        lastError = error;
        log.warn('[CloudPlaytime] MSAL CAS auth failed:', error);
      }
    }
    if (sisuToken) {
      try {
        return await acquireXalCasAuth(tokenStore, sisuToken);
      } catch (error) {
        lastError = error;
        log.warn('[CloudPlaytime] XAL fallback CAS auth failed:', error);
      }
    }
  }

  if (lastError) {
    throw formatAxiosStageError('XSTS', lastError);
  }
  throw new Error('Unable to acquire Xbox Live token for Content Access');
};

const requestContentAccessBinary = async (
  authorization: string,
  market: string,
  offering: string,
): Promise<Uint8Array> => {
  const url = `${CONTENT_ACCESS_BASE_URL}/all/v1?market=${encodeURIComponent(
    market,
  )}&offering=${encodeURIComponent(offering)}`;

  log.info('[CloudPlaytime] fetching live balance:', url);

  const response = await axios.get<ArrayBuffer>(url, {
    responseType: 'arraybuffer',
    timeout: 20 * 1000,
    headers: {
      Authorization: authorization,
      'Calling-App-Name': PLAY_XBOX_APP_NAME,
      'Calling-App-Version': PLAY_XBOX_APP_VERSION,
      'MS-CV': generateCorrelationVector(),
      Accept: 'application/x-protobuf, */*',
      'Cache-Control': 'no-cache',
    },
  });

  return response.data instanceof Uint8Array
    ? response.data
    : new Uint8Array(response.data as ArrayBuffer);
};

export const fetchRealCloudPlaytime = async (params?: {
  market?: string;
  offering?: string;
  userKey?: string;
  fallbackTier?: string;
}): Promise<ServerCloudPlaytimeSnapshot> => {
  const authorization = await getContentAccessAuthorization();
  const market = normalizeStoreMarket(params?.market);
  const rawOffering = String(params?.offering || 'xgpuweb').trim().toLowerCase();
  const offering =
    rawOffering === 'xgpuweb' || rawOffering === 'xgpuwebf2p'
      ? rawOffering
      : 'xgpuweb';

  let bytes: Uint8Array;
  try {
    bytes = await requestContentAccessBinary(authorization, market, offering);
  } catch (err: any) {
    const status = err?.response?.status;
    if (status === 400 && (market !== 'US' || offering !== 'xgpuweb')) {
      log.warn(
        `[CloudPlaytime] HTTP 400 for market=${market} offering=${offering}, retrying with market=US offering=xgpuweb`,
      );
      try {
        bytes = await requestContentAccessBinary(
          authorization,
          'US',
          'xgpuweb',
        );
      } catch (retryErr: any) {
        throw formatAxiosStageError('CAS', retryErr);
      }
    } else {
      throw formatAxiosStageError('CAS', err);
    }
  }

  const decoded = decodeContentAccessAllV1Response(bytes);
  const snapshot = buildSnapshotFromContentAccess(
    decoded,
    params?.fallbackTier,
  );

  saveServerCloudPlaytimeSnapshot(snapshot, params?.userKey);
  log.info(
    '[CloudPlaytime] live balance synced:',
    JSON.stringify({
      status: snapshot.status,
      tier: snapshot.tier,
      totalRemainingSeconds: snapshot.totalRemainingSeconds,
      periodicRemainingSeconds: snapshot.periodicRemainingSeconds,
      periodicMaxSeconds: snapshot.periodicMaxSeconds,
      purchasedRemainingSeconds: snapshot.purchasedRemainingSeconds,
      purchasedMaxSeconds: snapshot.purchasedMaxSeconds,
      resetFrequency: snapshot.resetFrequency,
    }),
  );

  return snapshot;
};

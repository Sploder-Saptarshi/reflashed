// What the visitor chose, kept in the page's localStorage as Flash Player's SettingsManager keeps it: `player` is its
// "settings" SharedObject, and each of `domains` the "<domain>/settings" one of the site a movie came from.

import type { ReflashedConfig } from './config';
import { toJSON } from '../common/to-json';

const KEY = 'reflashed.settings:' + location.origin;

/** klimit's special values. Others are KB. */
export const Limit = { Unlimited: -2, Denied: -1 } as const;

/** For all movies. */
export interface PlayerSettings {
  /** The panel's tab that was last shown. */
  panel?: number;
  /** Of the microphone. */
  gain?: number;
  echosuppression?: boolean;
  /** "Enable hardware acceleration" is off. */
  safefullscreen?: boolean;
  defaultCamera?: string;
  defaultMicrophone?: string;
  [name: string]: unknown;
}

/** For one site's movies. The ...Secure ones are for its https addresses. */
export interface DomainSettings {
  /** Room for SharedObjects. */
  klimit?: number;
  /** Camera and microphone. */
  allow?: boolean;
  allowSecure?: boolean;
  /** "Remember": without it Flash Player asks each time. */
  always?: boolean;
  alwaysSecure?: boolean;
  [name: string]: unknown;
}

export interface SettingsRecord {
  player: PlayerSettings;
  domains: Record<string, DomainSettings>;
  /** What the Global Settings window chose: it goes before the page's own options. */
  opts?: Partial<ReflashedConfig>;
}

const PLAYER_DEFAULTS: PlayerSettings = { gain: 50 };
const DOMAIN_DEFAULTS = { klimit: 100 } satisfies DomainSettings;

/** `value` if it is an object with names: the page's storage can hold anything under our key. */
const asObject = <T>(value: unknown): T | undefined =>
  typeof value === 'object' && value !== null && !Array.isArray(value) ? (value as T) : undefined;

export function readRecord(): SettingsRecord {
  let stored: unknown;
  try {
    stored = JSON.parse(localStorage.getItem(KEY) || '{}');
  } catch {
    // no storage here
  }

  const record = asObject<Partial<Record<keyof SettingsRecord, unknown>>>(stored) ?? {};
  return {
    ...record,
    player: asObject<PlayerSettings>(record.player) ?? {},
    domains: asObject<SettingsRecord['domains']>(record.domains) ?? {},
    opts: asObject<SettingsRecord['opts']>(record.opts),
  };
}

export function saveRecord(record: SettingsRecord): void {
  try {
    localStorage.setItem(KEY, toJSON(record));
  } catch {
    // private browsing
  }
}

function change(edit: (record: SettingsRecord) => void): void {
  const record = readRecord();
  edit(record);
  saveRecord(record);
}

/** Whether the browser lets the page keep anything. */
export function canSave(): boolean {
  try {
    localStorage.setItem(KEY + ':try', '1');
    localStorage.removeItem(KEY + ':try');
    return true;
  } catch {
    return false;
  }
}

export const playerSettings = (): PlayerSettings => ({ ...PLAYER_DEFAULTS, ...readRecord().player });

export const changePlayerSettings = (changes: PlayerSettings) =>
  change(({ player }) => Object.assign(player, changes));

export const domainSettings = (host: string) => ({ ...DOMAIN_DEFAULTS, ...readRecord().domains[host] });

export const changeDomainSettings = (host: string, changes: DomainSettings) =>
  change(({ domains }) => {
    domains[host] = { ...domains[host], ...changes };
  });

export const forgetDomain = (host: string) =>
  change(({ domains }) => {
    delete domains[host];
  });

/** Sites with a setting of their own. */
export const domainsWithSettings = () =>
  Object.keys(readRecord().domains).filter((host) => {
    const { klimit, always, alwaysSecure } = domainSettings(host);
    return klimit !== DOMAIN_DEFAULTS.klimit || always || alwaysSecure;
  });

/** Without a value the page decides. */
export const changeOption = (name: string, value: unknown) =>
  change((record) => {
    const options: Record<string, unknown> = { ...record.opts };
    if (value === undefined) {
      delete options[name];
    } else {
      options[name] = value;
    }

    record.opts = options;
  });

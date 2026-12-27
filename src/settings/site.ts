// What a movie's site may do and has stored. A site is the host of the movie's address.

import { SHARED_OBJECT_PREFIX, SHARED_OBJECTS } from '../common/storage-keys';
import type { PrivacyAnswer } from '../player/options';
import { domainSettings, domainsWithSettings, forgetDomain, Limit } from './record';
import { sum } from '../common/sum';

const toUrl = (url?: string): URL | null => {
  try {
    return new URL(url || location.href, location.href);
  } catch {
    return null;
  }
};

export const hostOf = (url?: string) => (toUrl(url) ?? location).hostname || 'localhost';
export const isSecure = (url?: string) => toUrl(url)?.protocol === 'https:';

// ---- camera and microphone (SettingsManager::DoPrivacyStatus)

/** Answers given since the page opened, without "Remember". */
const answers = new Map<string, PrivacyAnswer>();
const answerKey = (host: string, secure: boolean) => host + (secure ? ':secure' : '');

export const setSessionAnswer = (host: string, secure: boolean, allow: boolean) =>
  answers.set(answerKey(host, secure), allow ? 'allow' : 'deny');

export function forgetSessionAnswers(host: string): void {
  answers.delete(answerKey(host, false));
  answers.delete(answerKey(host, true));
}

/** The answer that the visitor had Flash Player remember. */
export function rememberedAnswer(host: string, secure: boolean): PrivacyAnswer {
  const { always, alwaysSecure, allow, allowSecure } = domainSettings(host);
  if (!(secure ? alwaysSecure : always)) {
    return 'ask';
  }

  return (secure ? allowSecure : allow) ? 'allow' : 'deny';
}

export function privacy(url?: string): PrivacyAnswer {
  const host = hostOf(url);
  const secure = isSecure(url);
  const remembered = rememberedAnswer(host, secure);

  return remembered === 'ask' ? (answers.get(answerKey(host, secure)) ?? 'ask') : remembered;
}

// ---- SharedObjects

/** The room in bytes (SettingsManager::GetDiskUsageLimit): -1 for any, 0 when the visitor allows none. */
export function limitBytes(url?: string): number {
  const { klimit } = domainSettings(hostOf(url));
  if (klimit === Limit.Unlimited) {
    return -1;
  }

  return klimit > 0 ? klimit * 1024 : 0;
}

/**
 * The keys that host/files/storage.ts keeps files under. Flash Player names a site's folder after its host, with a "#"
 * for some: .../#SharedObjects/<random>/#localhost/...
 */
const STORED_FILE = new RegExp(`^${SHARED_OBJECT_PREFIX}${SHARED_OBJECTS}[^/]+/#?([^/]+)/`);

/** What each site keeps: [key, host]. */
function storedFiles(): [key: string, host: string][] {
  let keys: string[] = [];
  try {
    keys = Object.keys(localStorage);
  } catch {
    // no storage here
  }

  return keys.flatMap((key): [string, string][] => {
    const host = STORED_FILE.exec(key)?.[1];
    return host ? [[key, host]] : [];
  });
}

const isSharedObject = (key: string) => key.endsWith('.sol');
const filesOf = (host: string) => storedFiles().filter(([, owner]) => owner === host);

/** Bytes in SharedObjects, and how many there are. They are stored as base64: 4 characters for 3 bytes. */
export function used(host: string): [bytes: number, files: number] {
  const sizes = filesOf(host)
    .filter(([key]) => isSharedObject(key))
    .map(([key]) => ((localStorage.getItem(key)?.length ?? 0) * 3) / 4);

  return [sum(sizes), sizes.length];
}

export const clear = (host: string) => filesOf(host).forEach(([key]) => localStorage.removeItem(key));

/** Sites with data or settings here. */
export function knownSites(): string[] {
  const withData = storedFiles().flatMap(([key, host]) => (isSharedObject(key) ? host : []));
  return [...new Set([...withData, ...domainsWithSettings()])].sort();
}

/** Deletes a site's data and settings. */
export function forgetSite(host: string): void {
  clear(host);
  forgetDomain(host);
  forgetSessionAnswers(host);
}

export function formatBytes(bytes: number): string {
  if (bytes < 1024) {
    return bytes.toFixed(0) + ' bytes';
  }

  return (bytes / 1024).toFixed(bytes < 10240 ? 1 : 0) + ' KB';
}

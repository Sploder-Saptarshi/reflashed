// What the visitor chose in the Settings panel, as it is kept and as it decides (src/settings/record.ts, site.ts).

import { expect, test } from '@playwright/test';
import { fakePage } from './lib/page';

fakePage();

const load = async () => ({
  record: await import('../../src/settings/record'),
  site: await import('../../src/settings/site'),
});

/** A file as host/files/storage.ts keeps it. */
const keep = (host: string, name: string, base64: string) =>
  localStorage.setItem(`reflashed:so:/Documents/#SharedObjects/R4ND/${host}/${name}`, base64);

test('a site has 100 KB unless the visitor gave it more, any amount, or none', async () => {
  const { record, site } = await load();
  const movie = 'https://a.com/games/x.swf';
  expect(site.limitBytes(movie)).toBe(100 * 1024);

  record.changeDomainSettings('a.com', { klimit: 1024 });
  expect(site.limitBytes(movie)).toBe(1024 * 1024);
  record.changeDomainSettings('a.com', { klimit: record.Limit.Unlimited });
  expect(site.limitBytes(movie)).toBe(-1);
  record.changeDomainSettings('a.com', { klimit: record.Limit.Denied });
  expect(site.limitBytes(movie)).toBe(0);
  record.changeDomainSettings('a.com', { klimit: 0 });
  expect(site.limitBytes(movie)).toBe(0);

  expect(site.limitBytes('https://b.com/x.swf'), 'another site').toBe(100 * 1024);
});

test('a camera answer without "Remember" lasts while the page is open, for that site and protocol', async () => {
  const { site } = await load();
  site.setSessionAnswer('cam.com', false, true);
  expect(site.privacy('http://cam.com/x.swf')).toBe('allow');
  expect(site.privacy('https://cam.com/x.swf')).toBe('ask');
  expect(site.privacy('http://other.com/x.swf')).toBe('ask');

  site.forgetSessionAnswers('cam.com');
  expect(site.privacy('http://cam.com/x.swf')).toBe('ask');
});

test('a remembered answer wins over one of this visit', async () => {
  const { record, site } = await load();
  record.changeDomainSettings('mic.com', { always: true, allow: false });
  site.setSessionAnswer('mic.com', false, true);
  expect(site.privacy('http://mic.com/x.swf')).toBe('deny');
  expect(site.privacy('https://mic.com/x.swf')).toBe('ask');

  record.changeDomainSettings('mic.com', { alwaysSecure: true, allowSecure: true });
  expect(site.privacy('https://mic.com/x.swf')).toBe('allow');
  expect(site.privacy('http://mic.com/x.swf')).toBe('deny');
});

test('a damaged record leaves the defaults, and can be written over', async () => {
  const { record } = await load();
  record.changeDomainSettings('a.com', { klimit: 5 });
  const [key] = Object.keys(localStorage);
  localStorage.setItem(key, '{"player":');

  expect(record.domainSettings('a.com').klimit).toBe(100);
  expect(record.playerSettings().gain).toBe(50);
  record.changePlayerSettings({ gain: 80 });
  expect(record.playerSettings().gain).toBe(80);
});

test('an option set back to what the page says is no longer kept', async () => {
  const { record } = await load();
  record.changeOption('volume', 0.5);
  record.changeOption('letterbox', 'on');
  record.changeOption('volume', undefined);
  expect(record.readRecord().opts).toEqual({ letterbox: 'on' });
});

test("what each site keeps, and deleting one site's leaves the others'", async () => {
  const { record, site } = await load();
  // 8 characters of base64 are 6 bytes
  keep('a.com', 'one.sol', 'AAAAAAAA');
  keep('a.com', 'sub/two.sol', 'AAAA');
  keep('a.com', 'picture.png', 'AAAAAAAA');
  keep('a.com.evil.net', 'one.sol', 'AAAA');
  // Flash Player puts a "#" before some folders' names
  keep('#localhost', 'one.sol', 'AAAA');
  localStorage.setItem('the page-s own', 'x');
  record.changeDomainSettings('set.com', { klimit: 10 });
  record.changeDomainSettings('default.com', { klimit: 100 });

  expect(site.used('a.com')).toEqual([9, 2]);
  expect(site.used('localhost')).toEqual([3, 1]);
  expect(site.knownSites()).toEqual(['a.com', 'a.com.evil.net', 'localhost', 'set.com']);

  site.forgetSite('a.com');
  site.forgetSite('set.com');
  expect(site.knownSites()).toEqual(['a.com.evil.net', 'localhost']);
  expect(localStorage.getItem('the page-s own')).toBe('x');
});

test('whatever else is under the settings’ key in the page’s storage counts as nothing chosen', async () => {
  const { record } = await load();
  const key = 'reflashed.settings:https://www.site.com';
  for (const stored of ['null', '5', '[1]', '{"player":7,"domains":[],"opts":"all"}', 'not JSON']) {
    localStorage.setItem(key, stored);
    expect(record.playerSettings(), stored).toEqual({ gain: 50 });
    record.changeDomainSettings('a.com', { klimit: 10 });
    expect(record.domainSettings('a.com').klimit, stored).toBe(10);
    expect(record.readRecord().opts, stored).toBeUndefined();
  }
});

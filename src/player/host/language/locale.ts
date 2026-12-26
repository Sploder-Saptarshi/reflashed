// flash.globalization: what Windows' regional settings tell Flash Player about a locale, from the browser's Intl.

import { listOf } from '../../../common/list-of';
import type { HostContext, HostImports } from '../context';

const REGIONS_BY_CURRENCY: Record<string, string> = {
  USD: 'US EC SV PR',
  EUR: 'AT BE CY DE EE ES FI FR GR HR IE IT LT LU LV MC MT NL PT SI SK',
  GBP: 'GB',
  JPY: 'JP',
  CNY: 'CN',
  TWD: 'TW',
  HKD: 'HK',
  KRW: 'KR',
  CAD: 'CA',
  AUD: 'AU',
  NZD: 'NZ',
  BRL: 'BR',
  MXN: 'MX',
  ARS: 'AR',
  CLP: 'CL',
  COP: 'CO',
  PEN: 'PE',
  RUB: 'RU',
  UAH: 'UA',
  PLN: 'PL',
  CZK: 'CZ',
  HUF: 'HU',
  RON: 'RO',
  BGN: 'BG',
  SEK: 'SE',
  NOK: 'NO',
  DKK: 'DK',
  ISK: 'IS',
  CHF: 'CH LI',
  TRY: 'TR',
  ILS: 'IL',
  INR: 'IN',
  THB: 'TH',
  VND: 'VN',
  IDR: 'ID',
  MYR: 'MY',
  SGD: 'SG',
  PHP: 'PH',
  ZAR: 'ZA',
  EGP: 'EG',
  SAR: 'SA',
  AED: 'AE',
};

const currencyOf = new Map(
  Object.entries(REGIONS_BY_CURRENCY).flatMap(([currency, regions]) =>
    regions.split(' ').map((region) => [region, currency]),
  ),
);

/** Where the week starts on Sunday, for browsers whose Intl.Locale does not say. */
const SUNDAY_FIRST = /^(US|CA|MX|JP|KR|TW|HK|IL|BR|AU|IN|TH|PH|CO|PE|ZA)$/;

/** getWeekInfo is new, weekInfo its older form; TypeScript knows neither. */
interface WeekInfo {
  firstDay: number;
}

type LocaleWithWeek = Intl.Locale & { getWeekInfo?(): WeekInfo; weekInfo?: WeekInfo };

const LATIN_GREGORIAN = { numberingSystem: 'latn', calendar: 'gregory' };

type Part = { type: string; value: string };

const partOf = (parts: Part[], type: string, fallback: string) =>
  parts.find((part) => part.type === type)?.value ?? fallback;

const joined = (parts: Part[]) => parts.map((part) => part.value).join('');

/** Windows has the no-break space where browsers have the narrow one. */
const plainSpaces = (text: string) => text.replace(/\u202f/g, '\u00a0');

function parseLocale(name: string): LocaleWithWeek {
  try {
    return new Intl.Locale(name.split('@')[0].replace(/_/g, '-'));
  } catch {
    return new Intl.Locale('en-US');
  }
}

/** Windows' picture of a date ("dddd, MMMM d, yyyy"), in CoreFoundation's letters. */
function datePattern(locale: string, options: Intl.DateTimeFormatOptions): string {
  const format = (more: Intl.DateTimeFormatOptions) =>
    new Intl.DateTimeFormat(locale, { ...LATIN_GREGORIAN, timeZone: 'UTC', ...more });

  // A day, hour and minute of one digit each show whether the pattern pads them
  const sample = Date.UTC(2023, 1, 5, 4, 7, 9);

  const monthPattern = (value: string) => {
    if (/^\d+$/.test(value)) {
      return 'M'.repeat(value.length);
    }

    const shortName = partOf(format({ month: 'short' }).formatToParts(sample), 'month', '');
    return value.length <= shortName.length && options.month === 'short' ? 'MMM' : 'MMMM';
  };

  const literal = (value: string) =>
    /[A-Za-z']/.test(value)
      ? `'${value.replace(/'/g, "''")}'`
      : value.replace(/[\u00a0\u202f\u200e\u200f]/g, ' ');

  const pictureOf = ({ type, value }: Part) => {
    switch (type) {
      case 'year':
        return 'yyyy';
      case 'month':
        return monthPattern(value);
      case 'day':
        return 'd'.repeat(value.length);
      case 'weekday':
        return 'EEEE';
      case 'hour':
        return (format({ hour: 'numeric' }).resolvedOptions().hour12 ? 'h' : 'H').repeat(value.length);
      case 'minute':
        return 'mm';
      case 'second':
        return 'ss';
      case 'dayPeriod':
        return 'a';
      case 'era':
        return '';
      default:
        return literal(value);
    }
  };

  return format(options).formatToParts(sample).map(pictureOf).join('').trim();
}

const known = new Map<string, string[]>();

/** The fields in the order apple/CoreFoundation/CFFormatter.m reads them. */
function describe(name: string): string[] {
  const locale = parseLocale(name);
  const id = locale.baseName;
  const { region = '' } = locale.maximize();
  const currency = currencyOf.get(region) ?? 'USD';

  const number = new Intl.NumberFormat(id, { ...LATIN_GREGORIAN, useGrouping: true }).formatToParts(
    -1234567.5,
  );
  const money = new Intl.NumberFormat(id, {
    ...LATIN_GREGORIAN,
    style: 'currency',
    currency,
    currencyDisplay: 'narrowSymbol',
  });
  const amount = money.formatToParts(1);

  // What stands before and after an amount's digits; Windows puts a negative one of dollars in brackets
  const digitsAt = amount.findIndex((part) => part.type === 'integer');
  const before = plainSpaces(joined(amount.slice(0, digitsAt)));
  const after = plainSpaces(
    joined(amount.slice(digitsAt).filter((part) => !/integer|decimal|fraction|group/.test(part.type))),
  );
  const inBrackets = id === 'en-US' || id === 'en';

  const names = (options: Intl.DateTimeFormatOptions, type: string, dates: number[]) => {
    const format = new Intl.DateTimeFormat(id, { ...LATIN_GREGORIAN, timeZone: 'UTC', ...options });
    return dates.map((date) => partOf(format.formatToParts(date), type, '')).join('|');
  };

  const months = listOf(12, (month) => Date.UTC(2023, month, 5));
  const weekdays = listOf(7, (day) => Date.UTC(2023, 0, 1 + day));

  const dayPeriod = (hour: number, fallback: string) => {
    const format = new Intl.DateTimeFormat(id, {
      ...LATIN_GREGORIAN,
      timeZone: 'UTC',
      hour: 'numeric',
      hour12: true,
    });
    return partOf(format.formatToParts(Date.UTC(2023, 0, 1, hour)), 'dayPeriod', fallback);
  };

  const week = locale.getWeekInfo?.() ?? locale.weekInfo ?? { firstDay: SUNDAY_FIRST.test(region) ? 7 : 1 };

  return [
    partOf(number, 'decimal', '.'),
    plainSpaces(partOf(number, 'group', ',')),
    currency,
    partOf(amount, 'currency', currency),
    before,
    after,
    (inBrackets ? '(' : '-') + before,
    after + (inBrackets ? ')' : ''),
    datePattern(id, { weekday: 'long', year: 'numeric', month: 'long', day: 'numeric' }),
    datePattern(id, { dateStyle: 'short' }),
    datePattern(id, { hour: 'numeric', minute: '2-digit', second: '2-digit' }),
    datePattern(id, { hour: 'numeric', minute: '2-digit' }),
    dayPeriod(9, 'AM'),
    dayPeriod(15, 'PM'),
    String((week.firstDay % 7) + 1),
    String(money.resolvedOptions().maximumFractionDigits),
    names({ month: 'long', day: 'numeric' }, 'month', months),
    names({ month: 'short', day: 'numeric' }, 'month', months),
    names({ weekday: 'long' }, 'weekday', weekdays),
    names({ weekday: 'short' }, 'weekday', weekdays),
    names({ weekday: 'narrow' }, 'weekday', weekdays),
  ];
}

const IGNORE_CASE = 1;
const NUMERICALLY = 64;
const IGNORE_ACCENTS = 128;
const IGNORE_WIDTH = 256;

/** `flags`: CFStringCompareFlags. */
function collate(a: string, b: string, flags: number, locale: string): number {
  if (flags & IGNORE_WIDTH) {
    a = a.normalize('NFKC');
    b = b.normalize('NFKC');
  }

  const options: Intl.CollatorOptions = {
    numeric: !!(flags & NUMERICALLY),
    sensitivity:
      flags & IGNORE_ACCENTS
        ? flags & IGNORE_CASE
          ? 'base'
          : 'case'
        : flags & IGNORE_CASE
          ? 'accent'
          : 'variant',
  };

  let collator;
  try {
    collator = new Intl.Collator(locale.replace(/_/g, '-').split('@')[0] || 'en-US', options);
  } catch {
    collator = new Intl.Collator('en-US', options);
  }

  // Windows sorts words: a hyphen or an apostrophe only counts when nothing else differs
  const wordA = a.replace(/['-]/g, '');
  const wordB = b.replace(/['-]/g, '');
  return (
    Math.sign(collator.compare(wordA, wordB)) ||
    Math.sign(a.length - wordA.length - (b.length - wordB.length))
  );
}

export function createLocale({ memory }: HostContext) {
  const imports: HostImports = {
    host_locale: (at: number, size: number) => memory.writeString(at, size, navigator.language || 'en-US'),

    host_locale_info: (nameAt: number, at: number, size: number) => {
      const name = memory.string(nameAt);
      const info = known.get(name) ?? describe(name);
      known.set(name, info);
      memory.writeString(at, size, info.join('\x01'));
    },

    host_collate: (a: number, aLength: number, b: number, bLength: number, flags: number, locale: number) =>
      collate(memory.utf16(a, aLength), memory.utf16(b, bLength), flags, memory.string(locale)),
  };

  return { imports };
}

// The visitor's time zone.

import type { HostImports, HostContext } from '../context';

const MINUTE = 60_000;
const DAY = 24 * 60 * MINUTE;

/** Minutes ahead of UTC. */
const offsetAt = (time: number) => -new Date(time).getTimezoneOffset();

interface Change {
  /** The first minute with the new offset. */
  time: number;
  from: number;
  to: number;
}

function changesIn(year: number): Change[] {
  const changes: Change[] = [];
  for (let day = Date.UTC(year, 0, 1); day < Date.UTC(year + 1, 0, 1); day += DAY) {
    if (offsetAt(day) === offsetAt(day + DAY)) {
      continue;
    }

    let before = day;
    let after = day + DAY;
    while (after - before > MINUTE) {
      const middle = before + Math.floor((after - before) / (2 * MINUTE)) * MINUTE;
      if (offsetAt(middle) === offsetAt(day)) {
        before = middle;
      } else {
        after = middle;
      }
    }

    changes.push({ time: after, from: offsetAt(day), to: offsetAt(after) });
  }

  return changes;
}

/** When a change happens every year, as Windows says it: month, weekday, week (5: the last) and minute of the day. */
function ruleOf({ time, from }: Change): number[] {
  const local = new Date(time + from * MINUTE);
  const day = local.getUTCDate();
  const daysInMonth = new Date(Date.UTC(local.getUTCFullYear(), local.getUTCMonth() + 1, 0)).getUTCDate();

  return [
    local.getUTCMonth() + 1,
    local.getUTCDay(),
    day + 7 > daysInMonth ? 5 : Math.ceil(day / 7),
    local.getUTCHours() * 60 + local.getUTCMinutes(),
  ];
}

/** Standard offset in minutes, then the rules for the start and the end of daylight saving; zeros: there is none. */
function describeZone(year: number): number[] {
  const changes = changesIn(year);
  let standard = Infinity;
  for (let day = Date.UTC(year, 0, 1); day < Date.UTC(year + 1, 0, 1); day += DAY) {
    standard = Math.min(standard, offsetAt(day));
  }

  // Windows' player ignores any other daylight saving
  const [first, second] = changes;
  const isUsual = changes.length === 2 && Math.abs(first.to - first.from) === 60 && first.from === second.to;
  if (!isUsual) {
    return [standard, 0, 0, 0, 0, 0, 0, 0, 0];
  }

  const [start, end] = first.to > first.from ? [first, second] : [second, first];
  return [standard, ...ruleOf(start), ...ruleOf(end)];
}

export function createTimeZone({ memory }: HostContext) {
  const imports: HostImports = {
    host_tz_offset: (time: number) => offsetAt(time) * 60,

    host_tz_dst: (time: number) => {
      const year = new Date(time).getFullYear();
      const winter = Number(new Date(year, 0, 1));
      const summer = Number(new Date(year, 6, 1));
      return offsetAt(time) > Math.min(offsetAt(winter), offsetAt(summer)) ? 1 : 0;
    },

    // platform/system/timezone.c keeps the minute it was read in the first of its ten numbers
    host_tz_rule: (at: number) => {
      const rule = memory.int32(at, 10);
      const minute = (Date.now() / MINUTE) | 0;
      if (rule[0] !== minute) {
        rule.set([minute, ...describeZone(new Date().getFullYear())]);
      }
    },
  };

  return { imports };
}

// A .swf in the address bar opens in player.html: rules for the browser, which redirects by itself.

type Rule = chrome.declarativeNetRequest.Rule;
type HeaderInfo = chrome.declarativeNetRequest.HeaderInfo;

const FLASH_TYPES = [
  'application/x-shockwave-flash',
  'application/futuresplash',
  'application/x-shockwave-flash2-preview',
  'application/vnd.adobe.flash.movie',
];

/** What a server says that does not know the type. */
const UNKNOWN_TYPES = ['application/octet-stream', 'application/binary-stream', 'binary/octet-stream', ''];

const NAMED_SWF = '^https?://[^?#]+\\.(swf|spl)([?#].*)?$';
/** No ":" in the path: a wiki's File:movie.swf is a page. */
const NAMED_SWF_NOT_WIKI = '^https?://[^?#:]+(:[0-9]+)?/[^?#:]*\\.(swf|spl)([?#].*)?$';

const RULE_IDS = [1, 2, 3];
const PROBE_RULE_ID = 9;

export async function openSwfAddresses(on: boolean): Promise<void> {
  const requests = chrome.declarativeNetRequest;
  if (!requests) {
    return;
  }

  const setRules = (conditions: Omit<chrome.declarativeNetRequest.RuleCondition, 'resourceTypes'>[]) =>
    requests.updateDynamicRules({
      removeRuleIds: RULE_IDS,
      addRules: conditions.map(
        (condition, i) =>
          ({
            id: RULE_IDS[i],
            action: {
              type: 'redirect',
              redirect: { regexSubstitution: chrome.runtime.getURL('player.html') + '#\\0' },
            },
            condition: { resourceTypes: ['main_frame'], ...condition },
          }) as Rule,
      ),
    });

  if (!on) {
    await setRules([]);
    return;
  }

  try {
    if (!(await knowsHeaderConditions())) {
      throw new Error('no header conditions');
    }

    // Chrome 128: by the answer's type, whatever the address looks like; an .swf address that answers with a page
    // stays a page
    await setRules([
      { regexFilter: '^https?://.*', responseHeaders: [{ header: 'content-type', values: FLASH_TYPES }] },
      { regexFilter: NAMED_SWF, responseHeaders: [{ header: 'content-type', values: UNKNOWN_TYPES }] },
      { regexFilter: NAMED_SWF, excludedResponseHeaders: [{ header: 'content-type' }] },
    ]);
  } catch {
    await setRules([{ regexFilter: NAMED_SWF_NOT_WIKI }]);
  }
}

/**
 * A browser that knows the condition refuses an empty list of headers; one that does not, refuses or ignores the whole
 * key.
 */
async function knowsHeaderConditions(): Promise<boolean> {
  const requests = chrome.declarativeNetRequest;
  const tryRule = (responseHeaders: HeaderInfo[]) =>
    requests.updateDynamicRules({
      removeRuleIds: [PROBE_RULE_ID],
      addRules: [
        {
          id: PROBE_RULE_ID,
          action: { type: 'allow' },
          condition: { urlFilter: '|http://reflashed.invalid/', responseHeaders },
        } as Rule,
      ],
    });

  try {
    await tryRule([{ header: 'x-any' }]);
  } catch {
    return false;
  }

  try {
    await tryRule([]);
    return false;
  } catch {
    return true;
  } finally {
    await requests.updateDynamicRules({ removeRuleIds: [PROBE_RULE_ID] });
  }
}

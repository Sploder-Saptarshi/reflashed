/**
 * Whether the extension can run scripts in a page's own world. Firefox before 128 and Chrome before 112 cannot:
 * legacy.ts.
 */
export const CAN_USE_PAGE_WORLD = !!chrome.scripting.ExecutionWorld?.MAIN;

/** Where the player's files are, with a slash at its end: scripts/userscript.ts. */
declare const SITE: string;

/** The scripts for the page's own world, which the build puts before index.ts. */
declare const runInPage: (window: Window, self: Window, globalThis: Window) => void;

/** The page's window, whatever `window` is here. */
declare const unsafeWindow: Window & typeof globalThis;

interface Window {
  /** Firefox, where a script is not in the page's world. */
  wrappedJSObject?: Window;
}

interface GMRequest {
  method: string;
  url: string;
  headers?: Record<string, string>;
  data?: Blob;
  binary?: boolean;
  /** Without cookies. */
  anonymous: boolean;
  responseType: 'arraybuffer';
  onload(response: GMResponse): void;
  onerror(response: { error?: string }): void;
  ontimeout(): void;
  onabort(): void;
}

interface GMResponse {
  status: number;
  /** After redirects. Userscripts for Safari has the second name. */
  finalUrl?: string;
  responseURL?: string;
  /** Lines of "name: value". */
  responseHeaders: string;
  response: ArrayBuffer | null;
}

/** Tampermonkey and Violentmonkey have the first, Greasemonkey the second. */
declare const GM_xmlhttpRequest: ((request: GMRequest) => unknown) | undefined;
declare const GM: {
  xmlHttpRequest(request: GMRequest): unknown;
  getValue(key: string): Promise<unknown>;
  setValue(key: string, value: string): Promise<void>;
  openInTab(url: string, inBackground: boolean): unknown;
};

/** Violentmonkey says here which world the script is in. */
declare const GM_info: { injectInto?: string } | undefined;

/** The manager's storage, menu and tabs. Greasemonkey has only GM's, which answer later. */
declare const GM_getValue: ((key: string) => unknown) | undefined;
declare const GM_setValue: ((key: string, value: string) => void) | undefined;
declare const GM_openInTab: ((url: string, inBackground: boolean) => unknown) | undefined;
declare const GM_registerMenuCommand: ((name: string, run: () => unknown) => unknown) | undefined;

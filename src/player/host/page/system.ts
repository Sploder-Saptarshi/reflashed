// The visitor's computer and the page: Capabilities, the clipboard, links, fscommand, the HTML parameters.

import { encodeText } from '../../../common/wasm-memory';
import type { HostContext, HostImports } from '../context';

const WINDOWS_NAMES: Record<string, string> = { '6.1': '7', '6.2': '8', '6.3': '8.1' };

/** As Flash Player names them: Capabilities.version's prefix, and Capabilities.os. */
function describeSystem(userAgent: string): { platform: string; os: string } {
  const windows = /Windows NT ([\d.]+)/.exec(userAgent);
  const mac = /Mac OS X (\d+[._]\d+(?:[._]\d+)?)/.exec(userAgent);

  if (!windows && (mac || /iPhone|iPad/.test(userAgent))) {
    return { platform: 'MAC', os: 'Mac OS ' + (mac?.[1].replace(/_/g, '.') ?? '10.15.7') };
  }

  if (!windows && /Linux|Android|CrOS|X11/.test(userAgent)) {
    return { platform: 'LNX', os: 'Linux' };
  }

  return { platform: 'WIN', os: 'Windows ' + (WINDOWS_NAMES[windows?.[1] ?? ''] ?? '10') };
}

export function createSystem({ memory, options, log, logVerbose }: HostContext) {
  /** The page's own copy: the system's needs a click. */
  let clipboard = '';
  let isFullScreen = false;

  /** The text's length, 0 when there is none or it does not fit. */
  const writeWhole = (at: number, size: number, text: string): number => {
    const bytes = encodeText(text + '\0');
    if (bytes.length > size) {
      return 0;
    }

    memory.write(at, bytes);
    return bytes.length - 1;
  };

  const imports: HostImports = {
    host_screen: (at: number) => memory.float32(at, 3).set(options.screen),

    // the system as Flash Player names it, and the screen in pixels (platform/page/capabilities.c)
    host_desktop: (at: number, size: number, screenAt: number) => {
      const scale = window.devicePixelRatio || 1;
      memory
        .int32(screenAt, 2)
        .set(
          screen.width ? [Math.round(screen.width * scale), Math.round(screen.height * scale)] : [1024, 768],
        );

      const { platform, os } = describeSystem(navigator.userAgent);
      const bytes = encodeText(`${platform}\0${os.slice(0, 100)}\0`);
      if (bytes.length > size) {
        return 0;
      }

      memory.write(at, bytes);
      return bytes.length;
    },

    host_online: () => Number(navigator.onLine !== false),

    host_clipboard_get: (at: number, size: number) => {
      memory.writeString(at, size, clipboard);
      return encodeText(clipboard).length;
    },
    host_clipboard_set: (at: number) => {
      clipboard = memory.string(at);
      navigator.clipboard?.writeText(clipboard).catch(() => {});
    },

    // getURL and navigateToURL (platform/page/navigation.c); postLength: -1 for GET
    host_navigate: (
      urlAt: number,
      targetAt: number,
      postAt: number,
      postLength: number,
      headersAt: number,
    ) => {
      const url = memory.string(urlAt);
      const target = memory.string(targetAt);
      const isPost = postLength >= 0;

      log('[openURL] ' + url);
      logVerbose(`[openURL] window "${target}"${isPost ? ', POST ' + postLength : ''}`);
      options.openURL(
        url,
        target || '_self',
        isPost ? memory.copy(postAt, postLength) : null,
        memory.string(headersAt),
      );
      return 1;
    },
    host_open_url: (at: number) => {
      const url = memory.string(at);
      log('[openURL] ' + url);
      options.openURL(url, '_blank');
      return 1;
    },

    host_page_param: (which: number, at: number, size: number) =>
      writeWhole(at, size, options.pageParam(which)),
    // the root movie's FlashVars: written when there is room, and their length either way
    host_flashvars: (at: number, size: number) => {
      if (typeof options.flashVars === 'function') {
        options.flashVars = options.flashVars();
      }

      const text = options.flashVars ?? '';
      const bytes = encodeText(text + '\0');
      if (bytes.length <= size) {
        logVerbose('[flashvars] ' + text);
        memory.write(at, bytes);
      }

      return bytes.length - 1;
    },

    host_fullscreen: (on: number) => {
      isFullScreen = !!on;
      options.fullscreen(isFullScreen);
    },
    host_fscommand: (command: number, args: number, projector: number) =>
      options.fscommand(memory.string(command), memory.string(args), !!projector),
    host_text_input: (on: number) => options.textInput(!!on),

    // Security.showSettings()
    host_show_settings: (panel: number) => {
      setTimeout(() => options.showSettings(panel), 0);
    },

    host_alert: (title: number, message: number, button: number) => {
      log(`[alert] ${memory.string(title)}: ${memory.string(message)} [${memory.string(button)}]`);
      return 0;
    },
  };

  return {
    imports,
    isFullScreen: () => isFullScreen,
    getClipboard: () => clipboard,
    setClipboard: (text: string) => {
      clipboard = text;
    },
  };
}

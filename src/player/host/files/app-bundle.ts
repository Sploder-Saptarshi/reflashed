// The files of the app the player believes it runs in (platform/system/file_system.c): the bundle AIR's packager would
// build around the movie, files loaded relative to it, and the ones the visitor picks in FileReference's dialogs.

import { encodeText } from '../../../common/wasm-memory';
import type { FileQuery } from '../../options';
import { errorMessage, type HostContext, type HostImports } from '../context';
import type { PickedFile, SaveTarget } from '../host-options';

const BUNDLE = '/var/mobile/Containers/Bundle/Application/AIR/AIRApp.app';

/** A movie from this size on is read in pieces: the player keeps its own copy, and wasm memory ends at 2 GB. */
const HELD_MOVIE_SIZE = 1 << 20;
/** The newest SWF version AIR 32 plays. */
const NEWEST_SWF_VERSION = 44;

const DIALOG_KINDS = ['open', 'save', 'multiple'] as const;
const SAVE = 1;

const FileChange = { Write: 1, Remove: 2, Complete: 3 } as const;

function applicationXml(movie: string, resolution: string): string {
  return `<?xml version="1.0" encoding="utf-8"?>
<application xmlns="http://ns.adobe.com/air/application/32.0">
  <id>com.example.reflashed</id>
  <filename>AIRApp</filename>
  <name>AIRApp</name>
  <versionNumber>1.0.0</versionNumber>
  <initialWindow>
    <content>${movie}</content>
    <renderMode>direct</renderMode>
    <depthAndStencil>true</depthAndStencil>
    <fullScreen>false</fullScreen>
    <autoOrients>false</autoOrients>
    <aspectRatio>landscape</aspectRatio>
  </initialWindow>
  <iPhone>
    <requestedDisplayResolution>${resolution}</requestedDisplayResolution>
  </iPhone>
</application>`;
}

function infoPlist(movie: string, resolution: string, swfVersion: number): string {
  return `<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key><string>com.example.reflashed</string>
  <key>CFBundleExecutable</key><string>AIRApp</string>
  <key>CFBundleName</key><string>AIRApp</string>
  <key>CFBundleShortVersionString</key><string>1.0.0</string>
  <key>CFBundleVersion</key><string>1.0.0</string>
  <key>CTInitialWindowContent</key><string>${movie}</string>
  <key>CTInitialWindowTitle</key><string>AIRApp</string>
  <key>CTNamespaceURI</key><string>http://ns.adobe.com/air/application/32.0</string>
  <key>CTMaxSWFMajorVersion</key><integer>${swfVersion}</integer>
  <key>CTAutoOrients</key><false/>
  <key>CTAspectRatio</key><string>landscape</string>
  <key>renderMode</key><string>direct</string>
  <key>CTRequestedDisplayResolution</key><string>${resolution}</string>
  <key>UIStatusBarHidden</key><false/>
  <key>UILaunchStoryboardName</key><string>LaunchScreen</string>
  <key>UIDeviceFamily</key><array><integer>2</integer></array>
</dict>
</plist>`;
}

/** The dialog's file types: "description\t*.a;*.b" a line. */
function parseFilters(text: string): FileQuery['filters'] {
  return text
    .split('\n')
    .filter(Boolean)
    .map((line) => {
      const [description, extensions] = line.split('\t');
      return {
        description,
        extensions: extensions
          .split(/[;,]/)
          .map((extension) => extension.trim())
          .filter(Boolean),
      };
    });
}

const safeName = (name: string) => name.replace(/[/\\\n]/g, '_') || '_';

export type Files = ReturnType<typeof createFiles>;

export function createFiles({ memory, options, log, logVerbose }: HostContext) {
  /** Files whose bytes stay here; the player knows them by their place in the list, from 1. Null: dropped. */
  const held: (Uint8Array | null)[] = [];
  let movieId = 0;
  /** What the movie saves with FileReference: the path, and what takes the bytes. */
  const saving = new Map<string, SaveTarget['write']>();
  let dialogs = 0;
  let onChange: (path: string, isRemoved: boolean) => void = () => {};

  const add = (path: string, bytes: Uint8Array) => {
    // the player keeps this copy
    const copy = memory.allocate(bytes);
    memory.withString(path, (at) => memory.exports.fw_vfs_add_file(at, copy, bytes.length));
  };

  const addHeld = (path: string, bytes: Uint8Array, date?: number): number => {
    const id = held.push(bytes);
    memory.withString(path, (at) => {
      memory.exports.fw_vfs_add_held(at, id, bytes.length);
      if (date) {
        memory.exports.fw_vfs_set_times(at, date);
      }
    });
    return id;
  };

  const read = (path: string): Uint8Array<ArrayBuffer> | null =>
    memory.withString(path, (at) => {
      const lengthAt = memory.exports.malloc(4);
      const data = memory.exports.fw_vfs_data(at, lengthAt);
      const [length] = memory.int32(lengthAt);

      memory.exports.free(lengthAt);
      return data ? memory.copy(data, length) : null;
    });

  /** The app bundle around the movie. */
  const addBundle = (movie: string, swf: Uint8Array) => {
    const resolution = options.screen[2] > 1 ? 'high' : 'standard';
    if (swf.length > HELD_MOVIE_SIZE) {
      movieId = addHeld(`${BUNDLE}/${movie}`, swf);
    } else {
      add(`${BUNDLE}/${movie}`, swf);
    }

    const swfVersion = Math.max(swf[3] || 0, NEWEST_SWF_VERSION);
    add(`${BUNDLE}/META-INF/AIR/application.xml`, encodeText(applicationXml(movie, resolution)));
    add(`${BUNDLE}/Info.plist`, encodeText(infoPlist(movie, resolution, swfVersion)));
    add(`${BUNDLE}/mimetype`, encodeText('application/vnd.adobe.air-application-installer-package+zip'));
  };

  /** Tells the player how a dialog ended: the picked files' paths, or null. */
  const answerDialog = (paths: string[] | null) =>
    memory.exports.reflashed_file_dialog_done(
      paths ? memory.allocateString(paths.map((path) => path + '\n').join('')) : 0,
    );

  const openDialog = async (kind: number, text: string, title: string) => {
    const folder = `/fileref/${++dialogs}`;
    let answer: unknown;
    try {
      answer = await options.fileDialog({
        kind: DIALOG_KINDS[kind],
        name: kind === SAVE ? text : '',
        title,
        filters: kind === SAVE ? [] : parseFilters(text),
      });
    } catch (e) {
      log('[file] ' + errorMessage(e));
    }

    const makeFolder = () => memory.withString(folder, (at) => memory.exports.fw_vfs_mkdir(at));

    if (kind === SAVE && answer) {
      const { name, write } = answer as SaveTarget;
      const path = `${folder}/${safeName(name)}`;

      makeFolder();
      saving.set(path, write);
      answerDialog([path]);
      return;
    }

    const files = (answer ?? []) as PickedFile[];
    if (!files.length) {
      answerDialog(null);
      return;
    }

    const names = files.map((file) => file.name);
    makeFolder();
    answerDialog(
      files.map((file, i) => {
        const isFirstOfItsName = names.indexOf(file.name) === i;
        const path = `${folder}/${isFirstOfItsName ? '' : i + '/'}${safeName(file.name)}`;

        addHeld(path, file.bytes, file.date);
        return path;
      }),
    );
  };

  const imports: HostImports = {
    // a file the bundle lacks: it is on the movie's site
    host_bundle_fetch: (pathAt: number, out: number) => {
      const bytes = options.fetchSync(memory.string(pathAt));
      if (!bytes) {
        return -1;
      }

      const copy = memory.allocate(bytes);
      memory.uint32(out)[0] = copy;
      return bytes.length;
    },

    host_file_read: (id: number, position: number, at: number, length: number) => {
      let bytes = held[id - 1];
      if (!bytes) {
        const again = options.swfAgain?.();
        bytes = again ?? new Uint8Array(0);
        log(`the movie is read again: ${again ? 'fetched again' : 'it could not be fetched'}`);
      }

      const end = position + length;
      memory.write(at, bytes.subarray(position, end));

      // read to its end: the player has its own copy now
      if (id === movieId && options.swfAgain) {
        held[id - 1] = end >= bytes.length ? null : bytes;
      }
    },

    // FileReference (platform/page/file_dialogs.c)
    host_file_dialog: (kind: number, text: number, title: number) => {
      void openDialog(kind, memory.string(text), memory.string(title));
      return 1;
    },

    host_vfs_changed: (at: number, change: number) => {
      const path = memory.string(at);
      logVerbose(`[vfs] ${['', 'write', 'remove', 'complete'][change]} ${path}`);

      if (change !== FileChange.Complete) {
        onChange(path, change === FileChange.Remove);
        return;
      }

      const save = saving.get(path);
      if (save) {
        setTimeout(() => {
          const bytes = read(path);
          if (bytes) {
            save(bytes);
          }
        }, 0);
      }
    },

    // loaderInfo.url and loaderURL (platform/system/sandbox.c): app:/<name>, the movie in AIR's bundle, to its web
    // address; other files relative to it
    host_map_url: (at: number, length: number, out: number, size: number) => {
      const url = memory.text(at, length);
      const { swfUrl, swfName } = options;

      let mapped = url;
      try {
        const name = decodeURI(url.replace(/^app:\/+/, ''));
        if (swfUrl) {
          mapped = name === swfName ? swfUrl : new URL(name, swfUrl).href;
        }
      } catch {
        // not an address: as it is
      }

      const bytes = encodeText(mapped + '\0');
      if (bytes.length <= size) {
        memory.write(out, bytes);
      }

      return bytes.length - 1;
    },
  };

  return {
    imports,
    add,
    addBundle,
    read,
    /** `listener` hears of every file the movie writes or removes. */
    setOnChange: (listener: typeof onChange) => {
      onChange = listener;
    },
  };
}

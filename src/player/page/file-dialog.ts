// FileReference's dialogs, as the browser has them: its own file picker; and to save, its save dialog where there is
// one, or else a download, for which it asks or not as the visitor has set it.

import type { FileAnswer, PickedFile, SaveTarget } from '../host/host-options';
import type { FileQuery } from '../options';

/** Chromium's; not inside another site's frame. */
type SaveFilePicker = (options: { suggestedName?: string }) => Promise<FileSystemFileHandle>;

const REVOKE_DELAY = 60_000;

export function download(name: string, bytes: Uint8Array<ArrayBuffer>): void {
  const link = document.createElement('a');
  link.href = URL.createObjectURL(new Blob([bytes]));
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), REVOKE_DELAY);
}

async function pickSaveTarget(suggestedName?: string): Promise<SaveTarget | null> {
  const { showSaveFilePicker } = window as { showSaveFilePicker?: SaveFilePicker };
  if (showSaveFilePicker) {
    try {
      const file = await showSaveFilePicker(suggestedName ? { suggestedName } : {});
      return {
        name: file.name,
        write: async (bytes) => {
          const writable = await file.createWritable();
          await writable.write(bytes);
          await writable.close();
        },
      };
    } catch (e) {
      if ((e as Error).name === 'AbortError') {
        return null;
      }
      // not allowed here
    }
  }

  const name = suggestedName || 'download';
  return { name, write: (bytes) => download(name, bytes) };
}

/** An <input>'s `accept`; '' when one of the patterns is not a plain "*.png". */
function toAccept({ filters }: FileQuery): string {
  const patterns = filters.flatMap((filter) => filter.extensions);
  const extensions = patterns.map((pattern) => /^\*(\.[^.*?\s]+)$/.exec(pattern)?.[1]);
  return extensions.every(Boolean) ? extensions.join(',') : '';
}

/** Those whose dialog is open: the browser drops an <input> that nothing refers to, and its dialog's answer with it. */
const openInputs = new Set<HTMLInputElement>();

async function pickFiles(query: FileQuery): Promise<PickedFile[]> {
  const input = document.createElement('input');
  input.type = 'file';
  input.multiple = query.kind === 'multiple';
  input.accept = toAccept(query);

  openInputs.add(input);
  const files = await new Promise<File[]>((resolve) => {
    input.onchange = () => resolve([...input.files!]);
    input.oncancel = () => resolve([]);
    input.click();
  });
  openInputs.delete(input);

  return Promise.all(
    files.map(async (file) => ({
      name: file.name,
      date: file.lastModified,
      bytes: new Uint8Array(await file.arrayBuffer()),
    })),
  );
}

/** null: canceled, or the browser would show none because nobody clicked. */
export async function showFileDialog(query: FileQuery): Promise<FileAnswer> {
  // not in Firefox before 120
  const activation: UserActivation | undefined = navigator.userActivation;
  if (activation && !activation.isActive) {
    return null;
  }

  return query.kind === 'save' ? pickSaveTarget(query.name) : pickFiles(query);
}

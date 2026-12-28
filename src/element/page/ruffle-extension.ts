// The visitor's Ruffle extension. Where it is, it plays the page's Flash, and we stand aside.

type Source = { __reflashed?: boolean };

/** It has registered: our stand-in's source of the same name is marked. */
export function hasRuffleExtension(): boolean {
  const { RufflePlayer } = window as { RufflePlayer?: { sources?: { extension?: Source } } };
  const source = RufflePlayer?.sources?.extension;
  return !!source && !source.__reflashed;
}

/**
 * Its content script asks Ruffle to load with this message, after ours have started. Ruffle may hear it before we do,
 * or after: its own listener is there from document_start, or not until its script has loaded.
 */
export function onRuffleExtension(then: () => void): void {
  const hear = ({ source, data }: MessageEvent) => {
    const message = data as { to?: unknown; data?: { type?: unknown } } | null;
    if (source === window && message?.to === 'ruffle_page' && message.data?.type === 'load') {
      removeEventListener('message', hear);
      then();
    }
  };
  addEventListener('message', hear);
}

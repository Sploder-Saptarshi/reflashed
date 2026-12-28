// A Ruffle beside a site's own player: the visitor's extension, or a copy that the page loads too. Ours plays.

/**
 * A Ruffle takes over from whatever RufflePlayer holds, and one that has started does not start again. Its elements
 * that are in the page already are taken back in page-content.ts.
 */
export function holdOffRuffle(): void {
  const page = window as { RufflePlayer?: { invoked?: boolean } };
  try {
    (page.RufflePlayer ??= {}).invoked = true;
  } catch {
    // frozen: then its elements are taken back as they come
  }
}

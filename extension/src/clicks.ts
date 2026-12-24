// What a page or a movie can ask for by itself (a settings tab) is given only to the visitor's own click or key.

const COUNTS_MS = 5000;

/** Watches from now on. The answer says whether there was one just now, once for each. */
export function watchClicks(): () => boolean {
  let last = -Infinity;
  for (const type of ['pointerdown', 'pointerup', 'keydown']) {
    document.addEventListener(type, (e) => e.isTrusted && (last = performance.now()), true);
  }

  return () => {
    const recent = performance.now() - last <= COUNTS_MS;
    last = -Infinity;
    return recent;
  };
}

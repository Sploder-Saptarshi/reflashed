// The theme, before anything is painted: scripts/first-paint.ts puts this into the head of each page. The page's own
// script comes at its end, by when a visitor of the dark theme would have seen the light one.

import { isDark } from '../src/options-page/theme';

document.documentElement.dataset.theme = isDark() ? 'dark' : 'light';

// Its switch is ticked as the parser puts it in: ticked by a later script, it would be seen moving over. (A script right
// after it would do, but browsers may paint what they have before they run one.)
const parsed = new MutationObserver(() => {
  const box = document.querySelector<HTMLInputElement>('#dark');
  if (box) {
    box.checked = isDark();
    parsed.disconnect();
  }
});
parsed.observe(document, { childList: true, subtree: true });

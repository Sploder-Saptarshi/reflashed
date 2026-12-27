// Light or dark, on the extension's own pages: as the system has it, until the visitor chooses with the switch in the
// settings' header. The choice is in localStorage, which the pages share and which is read before the first paint.

const KEY = 'theme';

const systemDark = matchMedia('(prefers-color-scheme: dark)');

export const isDark = () => (localStorage.getItem(KEY) ?? (systemDark.matches ? 'dark' : 'light')) === 'dark';

/** Dresses the page, again whenever the choice or the system changes. `changed` hears which it is. */
export function followTheme(changed: (dark: boolean) => void = () => {}): void {
  const apply = () => {
    const dark = isDark();
    document.documentElement.dataset.theme = dark ? 'dark' : 'light';
    changed(dark);
  };

  apply();
  systemDark.addEventListener('change', apply);
  // another of the extension's pages
  addEventListener('storage', apply);
  // back on a page that the browser kept as it was, and which heard nothing in the meantime
  addEventListener('pageshow', (event) => {
    if (event.persisted) {
      apply();
    }
  });
}

/** A switch that is on in the dark. */
export function themeSwitch(box: HTMLInputElement): void {
  followTheme((dark) => {
    box.checked = dark;
  });
  box.onchange = () => {
    localStorage.setItem(KEY, box.checked ? 'dark' : 'light');
    document.documentElement.dataset.theme = box.checked ? 'dark' : 'light';
  };
}

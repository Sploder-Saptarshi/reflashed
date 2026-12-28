// The installed fonts of our windows and screens, under names of our own. A page's @font-face applies inside our
// shadow trees too: one that declares "Segoe UI" would otherwise set our title bars in its font.

/** Our name for a family, and the installed fonts that can be it: the first there is, regular and bold. */
const FAMILIES: [string, string[]][] = [
  ['Reflashed UI', ['Segoe UI', 'SegoeUI', 'Noto Sans', 'DejaVu Sans']],
  ['Reflashed Dialog', ['Microsoft Sans Serif', 'MS Sans Serif', 'Tahoma', 'Arial', 'Liberation Sans']],
  ['Reflashed Small', ['Arial', 'Liberation Sans']],
];

let added = false;

export function addUiFonts(): void {
  if (added) {
    return;
  }

  added = true;
  for (const [family, installed] of FAMILIES) {
    for (const [weight, suffix] of [
      ['400', ''],
      ['700', ' Bold'],
    ]) {
      const source = installed.map((name) => `local('${name}${suffix}')`).join(', ');
      const face = new FontFace(family, source, { weight });
      document.fonts.add(face);
      // at once, so that a menu is measured with it; where none is there, the style sheets' next family serves
      face.load().catch(() => {});
    }
  }
}

// The ActionScript 1 and 2 movies of tests/windows/context-menus.spec.ts (Menus3.hx has those in ActionScript 3). Each
// gives the movie, or a clip on it, a context menu: hidden built-in items, items of its own, Stage.showMenu, onSelect.
// The orange box is named _root.box, and at 150,150.

import {
  actions,
  backgroundColour,
  box,
  movie,
  movieClip,
  place,
  showFrame,
  type Tag,
} from '../../lib/swf/writer';

/**
 * Before each script. item() makes an item that moves the box when it is picked. The menu must not be a variable
 * named menu: on the main timeline that is _root.menu.
 */
const HELPERS = `
  function item(caption, separatorBefore, enabled, visible) {
    var onPick = function () {
      _root.box._x = 200;
    };
    return new ContextMenuItem(caption, onPick, separatorBefore, enabled, visible);
  }

  function add(menu, caption, separatorBefore, enabled, visible) {
    menu.customItems.push(
      item(caption, separatorBefore == true, enabled != false, visible != false)
    );
  }

  function without(name) {
    custom.builtInItems[name] = false;
  }

  custom = new ContextMenu();
`;

const quoted = (captions: string[]) =>
  captions.map((caption) => `add(custom, ${JSON.stringify(caption)});`).join('\n');

/** How items are named, and which names Flash refuses (its own, and those of its settings). */
const TRICKY_CAPTIONS = [
  'P & Q',
  'R&S',
  'T&&U',
  '&Volt',
  'Playground',
  'Ab',
  'My settings',
  'print...',
  'Zoom',
  'About us',
  '  trimmed  ',
  'L'.repeat(110),
  'aa',
  'A&A',
  'low',
];

/** AAA to QQQ: more than the 15 items that Flash shows. */
const SEVENTEEN_CAPTIONS = Array.from({ length: 17 }, (_, i) => String.fromCharCode(65 + i).repeat(3));

/** Movies of two frames that stop at the first, unless they say otherwise. */
const scripts: Record<string, { script: string; plays?: boolean }> = {
  // --- a: the whole movie's menu
  a0: { script: '' },
  a1: { script: 'Stage.showMenu = false;' },
  a2: { script: 'custom.hideBuiltInItems(); _root.menu = custom;' },
  a3: {
    script: `
      custom.hideBuiltInItems();
      add(custom, 'Hello');
      add(custom, 'Off', true, false);
      add(custom, 'Gone', false, true, false);
      _root.menu = custom;
    `,
  },
  a4: { script: "add(custom, 'Hello'); Stage.showMenu = false; _root.menu = custom;" },
  a5: { script: "without('zoom'); without('quality'); without('print'); _root.menu = custom;" },
  a6: { script: 'custom.hideBuiltInItems(); _root.box.menu = custom;' },
  a7: { script: "add(custom, 'Hello'); _root.menu = custom;" },
  a8: {
    script: `
      without('play');
      without('loop');
      without('rewind');
      without('forward_back');
      without('save');
      _root.menu = custom;
    `,
  },

  // --- c: menus of clips, and changes to menus
  c0: { script: "custom.hideBuiltInItems(); add(custom, 'BoxItem'); _root.box.menu = custom;" },
  c1: {
    script: `
      custom.hideBuiltInItems();
      add(custom, 'Root');
      _root.menu = custom;
      boxMenu = new ContextMenu();
      add(boxMenu, 'Box2');
      _root.box.menu = boxMenu;
    `,
  },
  c2: {
    script: `
      add(custom, 'Settings');
      add(custom, 'A');
      add(custom, 'B', true);
      add(custom, 'C', true, false);
      add(custom, 'Dee\\nEff');
      add(custom, 'A');
      add(custom, '');
      _root.menu = custom;
    `,
  },
  c3: {
    script: `
      custom.onSelect = function () {
        this.customItems[0].caption = 'Changed';
      };
      add(custom, 'First');
      _root.menu = custom;
    `,
  },
  c4: { script: '', plays: true },
  c5: {
    script: `
      custom.hideBuiltInItems();
      _global.x = 1;
      MovieClip.prototype.menu = custom;
    `,
  },

  // --- d: captions, many items, onSelect's arguments
  d0: {
    script: `
      custom.hideBuiltInItems();
      ${quoted(TRICKY_CAPTIONS)}
      custom.customItems.push(new ContextMenuItem('nofn'));
      _root.menu = custom;
    `,
  },
  d1: {
    script: `
      custom.hideBuiltInItems();
      ${quoted(SEVENTEEN_CAPTIONS)}
      custom.customItems[3].separatorBefore = true;
      custom.customItems[5].visible = false;
      _root.menu = custom;
    `,
  },
  d2: {
    script: `
      custom.hideBuiltInItems();
      custom.onSelect = function (object, shownMenu) {
        shownMenu.customItems[0].caption = _root.box._name;
        object._x = 30;
      };
      add(custom, 'First');
      _root.menu = custom;
    `,
  },
};

const orangeBox = box(1, 100, 100, 0xffc800);

const oneBox = ({ script, plays = false }: { script: string; plays?: boolean }) =>
  movie({ version: 8, width: 550, height: 400 }, [
    backgroundColour(0x336699),
    orangeBox,
    place({ id: 1, depth: 1, x: 150, y: 150, name: 'box' }),
    actions(`${HELPERS} ${script} ${plays ? '' : 'stop();'}`),
    showFrame,
    showFrame,
  ]);

/** e: menus of a clip and of the clip in it (_root.outer and _root.outer.inner), in SWF 7 and 8 */
const nestedScripts: Record<string, string> = {
  e0: "_root.outer.menu = menuOf('Box');",
  e1: "_root.outer.menu = menuOf('Box'); _root.menu = menuOf('Root');",
  e2: `
    _root.outer.menu = menuOf('Outer');
    _root.menu = menuOf('Root');
    _root.outer.inner.menu = menuOf('Inner');
  `,
  e3: `
    _root.outer.menu = menuOf('Box');
    _root.menu = menuOf('Root');
    _root.outer.onRelease = function () {};
  `,
};

function nestedClips(script: string, version: number) {
  const holding = (id: number, content: Tag[]) => movieClip(id, [...content, showFrame]);
  return movie({ version, width: 550, height: 400 }, [
    backgroundColour(0x336699),
    orangeBox,
    box(2, 50, 50, 0xc80000),
    holding(3, [place({ id: 2, depth: 1, name: 's' })]),
    holding(4, [
      place({ id: 1, depth: 1, name: 's' }),
      place({ id: 3, depth: 2, x: 50, y: 50, name: 'inner' }),
    ]),
    place({ id: 4, depth: 1, x: 150, y: 150, name: 'outer' }),
    actions(`
      function menuOf(caption) {
        var menu = new ContextMenu();
        menu.hideBuiltInItems();
        var onPick = function () {
          _root._x = 40;
        };
        menu.customItems.push(new ContextMenuItem(caption, onPick, false, true, true));
        return menu;
      }

      ${script}
      stop();
    `),
    showFrame,
  ]);
}

export function menuMovies(): Record<string, Uint8Array> {
  const movies: Record<string, Uint8Array> = {};
  for (const [name, one] of Object.entries(scripts)) {
    movies[name] = oneBox(one);
  }

  for (const [name, script] of Object.entries(nestedScripts)) {
    movies[`${name}_7`] = nestedClips(script, 7);
    movies[`${name}_8`] = nestedClips(script, 8);
  }

  return movies;
}

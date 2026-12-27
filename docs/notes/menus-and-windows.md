# Menus and windows

The context menu, Settings, About, and the start and loading screens.

## The first context menu and settings

**Context menu.** On a right press AIR's View dispatches MouseEvent.CONTEXT_MENU (not when the movie listens for
rightMouseDown, as Flash Player 11.2+); AS3 InteractiveObject.onContextMenuEvent then calls the menu's
dispatchContextMenuSelect and display, both made native: MENU_SELECT goes to the menu (owner from
InteractiveObject::_setContextMenuOwner, target kept as CorePlayer's custom-menu weak ref), and display() marks the menu
for the page. A wrapper around EventDispatcherObject::DispatchMouseEvent (`ir-patches.txt` renames the original) notes
whether CONTEXT_MENU went out at all. The page (src/player/, src/windows/context-menu.ts) shows the movie's items, then
the built-ins its ContextMenu leaves on: Zoom In/Out, Show All, Quality, Play, Loop, Rewind, Forward, Back
(PlayerDebugger's handlers inside CorePlayer at +68; the root timeline's frame count at ScriptThread+96 decides the
timeline items), then Settings and About. A custom item gets MENU_ITEM_SELECT (MenuItemEventManagerAS3's steps).

**Settings, storage.** src/settings/: Flash Player's Settings panel in 7.css (Privacy: camera/microphone ask/allow/deny,
answered by AVCaptureDevice's authorization; Local Storage: the site's limit, default 100 KB, use, delete) and About.
The app's home directory (SharedObjects, files under Documents/Library) persists in localStorage per SWF URL
(src/player/host/): written once per frame for changed files, restored before main; over the limit a file stays for the
session only.

## The Settings panel is Flash Player's own movie

- **Settings panel 1:1.** An HTML panel was a look-alike. FP35 carries its own Settings movie (a CWS v6 SWF, 215x138)
  inside the binary; `native/avm1/movies/copy_movies.py` copies it to `$W/avm1/settings.swf` and puts one DoAction in
  front of frame 1 standing in for SettingsManager: `inputState` from FlashVars `is_*`, `CheckVisibility` (without it
  the movie ignores clicks), `System.security.escapeDomain` (without it the domain line is empty), and a 20 ms poll that
  reports a set `AlertResponse` as `getURL("http://reflashed-settings.invalid/ <answer>?...")`.
  `src/settings/panel-movie.ts` plays it in a second player over the movie; keys go only to it while it is up. The build
  copies it into the assets (scripts/bundle.ts).
- The panel is a player, and every player asks the panel for the visitor's choices: a circle. The player owns the
  interface (`src/player/settings-panel.ts`) and `start()` takes it; `src/engine.ts`, the script's entry, hands it
  `FlashSettings`, and the panel hands it on to its own player.

## The Settings panel inside the movie

**Settings panel.** The panel (FP35's settings movie in a second player) was a fixed-position box over the page at the
canvas's place: it did not move or scroll with the element and left the movie as it was. FP35 (its disassembly):
SettingsManager::CanDisplay centres the 215 x 138 panel (times the scaling factor) in the View's client rect, the whole
player area, not the stage rect, and returns false when that area is smaller than the panel; DoLayout gives the settings
layer the inverse camera matrix, so the panel is 1:1 whatever the movie's scale mode. The movie is not stopped
(IsPlayerUIActive only lets the settings movie's actions run at once; IsSettingsUIUp is used for full screen); Flash
Player dims the movie behind the panel. src/settings/ now puts `#flash-settings` inside the player (the canvas's parent:
the element's shadow root, or the test page's box, made position:relative), covering the canvas with rgba(0,0,0,.5), the
panel centred at floor((w - 215) / 2), floor((h - 138) / 2) and kept there by a ResizeObserver. Pointer, wheel and key
events stop at the overlay (a click on the dimmed movie gives the panel the focus back), the context menu is off there,
and src/player/'s modal check looks for the panel in the canvas's root node (it was document-only, so it never saw a
panel inside a shadow root). A player area smaller than 215 x 138 opens no panel, and a storage request is answered
"deny", as CanDisplay makes Flash Player do. The movie keeps running behind the panel, as in Flash Player. Checked at
550x400 showall, 800x300 noscale, 300x600 exactfit, 215x138 noborder (panel fills it), 200x150 (none).

## Settings kept as SettingsManager keeps them

**Settings panel** (src/settings/): one record as SettingsManager keeps it, per-site limits, "Remember", the storage
request, the tab last shown; Flash Player does dim the movie behind it. **Links and page security** (navigation.c,
sandbox): #2051, #2060, #2137, #2146, #2149 by allowScriptAccess, allowNetworking and the sites of page and movie.

## The menu and the page's styles; device tabs

**The context menu and the page's styles**: the checked items and "Quality" inherited the page's centred text. The menu
starts from `all: initial` now, and has its own values for what a page may say about `ul` and `li` and so do the dialogs
of `src/settings/`.

**The microphone and camera tabs of the Settings panel** follow what a browser allows:

- A browser names its devices only after a permission. Until then the lists hold a placeholder; `fwDevices`
  (`settings_code.py`) rebuilds the open tab's menu once the names are known. Chrome's "(vvvv:pppp)" is cut off, equal
  names are numbered.
- Opening the microphone tab asks nothing: a note in its empty corner says "Click here to test the microphone.", and a
  click asks. The camera tab has Adobe's own click on the preview. The note also says when the browser waits for an
  answer, blocks the device, finds none, or the device is in use.
- Chrome ignores `deviceId: { ideal }` (it opened the default device every time), so a chosen device is asked for with
  `exact`, and any other if it is gone.
- A choice made earlier was never used: Flash looks for `defaultcamera` in lower case and our code compared with
  `Camera`. A choice now reaches a running movie too (`CameraInstanceManager::DefaultChanged`,
  `MicrophoneInstanceManager::DefaultChanged` and `SettingChanged` for volume and echo).
- Panel and movies share one permission and one open device (`clone()` of the track): cameras in Firefox and on Windows
  often open only once.
- Everything the panel opened stops when its tab or the panel closes.

## The menu and About as on Windows

Measured from a recording of the Windows 7 projector (Flash Player 13) and from Adobe's 32 projector under Wine.

- **Zoom commands.** 100% and Show All both ran AIR's `Zoom100`. That one is 100% (scale mode noScale); Show All is
  `DisplayList::Home`. Command 14 is now Show All. `state` also says whether the picture is zoomed (camera rectangle
  set) or at 100%, and the menu's ticks come from it: at the start Show All is ticked and Zoom Out grey; after 100% that
  one is ticked; zoomed in, neither, and Zoom Out works. Same as Adobe's at each step.
- **Drawing** (`context-menu.css`): Windows' thin dark blue tick as an SVG path instead of the "✔" character, also in
  Quality (no radio dots); 8 px separators, the arrow centred, room to the right of the text; menus fade in and the
  chosen item fades out alone.
- **Print...** prints the picture on the stage. The canvas can only be read in the frame that drew it, so the frame loop
  takes it after a redraw.
- **About** has the layout of Adobe's dialog template (500 x 117, MS Sans Serif 8, classic OK button). Its icon is drawn
  here, not Adobe's; the first line adds "(Reflashed)", and its tooltip has the JIT state and the licences.
- **The dialogs are windows** (`src/settings/` `dialog`): the title bar drags them (left button; Escape puts them back;
  part of the title bar always stays on the page), Tab stays inside, the focus returns to the movie. Modal to the player
  only, as Adobe's: the movie is covered and a click on it makes the frame blink. The rest of the page is like another
  program: it gets its clicks and keys and the frame turns inactive, as when the browser loses the focus (`blur`,
  `document.hasFocus`). The window stays in the middle of the player until it is dragged; a smaller page pushes it in, a
  larger one gives it its place back. Windows 7 lights the X under the pointer in an inactive window too, which 7.css
  does not: `windows.css` does.
- **Selecting text**: none in the menu and the dialogs, except in fields; dragging or double-clicking in the movie
  selects nothing of the page; the text of the player's error message can be selected.
- **Windows' opening and closing** (`OPEN` and `CLOSE` in `src/settings/`): a perspective, scale and opacity fitted to
  each frame of the recording. Opening: 265 ms from 0.925 of the size, tilted, fading in quickly; closing: 250 ms to
  0.948, tilted the other way, fading late. No animation with prefers-reduced-motion. The page behind is not darkened.
- **Glass**: Windows 7 adds up, in sRGB bytes, the background blurred by a Gaussian of deviation 3 (49%), the window
  colour times that blur's brightness (43%) and the colour itself (8%), the balances it writes at its default intensity
  (DWMBlurGlass's `AeroBackdrop`, komarugram's measurements; OpenGlass's deviation). In Chromium an SVG filter in
  `backdrop-filter` computes exactly that, to the byte (src/windows/glass.ts). Safari and Firefox accept `url()` there
  and draw nothing, so they get CSS filters and a tint fitted to the formula, a few levels of 255 off. The demo's window
  has the same, in green. The filter is on the animated element itself: on a child, an opacity below 1 above it would
  hide the page from it. Without `backdrop-filter`: the opaque frame.
- **Reflections**: the streaks are 7.css's imitation (Windows' are a bitmap of its theme). They stay on the screen and
  follow the window sideways by an eighth of the distance from its middle to the screen's, as komarugram measured. The
  demo's do not: its window stands in the middle.

## Global Settings; when windows open

- The window has every player option that the settings page has: add one to both (a test compares them; the window
  colour had been forgotten). The page's section "Where" is not for it: that says on which sites the player works at
  all. It is what a site that brings the player gets, and stays per site: it runs among the page's scripts.
- All its tabs lie in one grid cell, so the fullest one gives the window its height. A height in pixels had been right
  for four rows and cut the margin off the fifth.
- The userscript's settings page is the extension's (`extension/src/options.html`, `src/options-page/`), built into the
  site as `settings.html`. The manager keeps the settings (`GM_setValue`), and the userscript changes them for that
  address only, not in a frame: any other page could ask as well as the player in it.
- **Global Settings** used to open macromedia.com's `player_settings_<lang>` (a 404 now). With the extension it opens
  the extension's options page: `options.globalSettings` goes through the page script and the bridge to the background
  script's `openOptionsPage`. The bridge does it only within 5 seconds of a trusted click or key, once each, since
  `Security.showSettings` lets a movie ask for it. The extension's own player page calls it directly.
- Without the extension: a window of the player (`openGlobal` in src/settings/). The site-wide choices are `opts` in the
  `reflashed.settings:<origin>` record; `option()` of reflashed.js reads them where it reads the extension's settings
  (`user()`), so both work alike: the visitor's before the element's before the page's. Nothing chosen, nothing changes.
  Stored Data is Adobe's Website Storage and Website Privacy: hosts from the stored `.sol` keys and the `domains`
  record; Delete needs a second click.
- **The "?" of the Settings panel** never worked: `getHelpURL` is `ASNative(2107, 99)`, which AIR does not have.
  `copy_movies.py` gives the button `fwHelpPage` (same length), which reports `help` to the page, and that opens Global
  Settings.
- **The About window came too early.** Its animation is Windows' own 265 ms, but it began in the frame of the click. In
  the recording (30 pictures a second) the menu is gone at picture 2891, its chosen item fades until 2898 and the
  window's first trace is at 2901. The menu now waits 320 ms before it opens About or Global Settings. The Settings
  panel, 13 to 18 pictures there, takes its time to load here anyway.

## The start and loading screens

- **One screen** (`drawScreen` in src/element/screen/) for the play button, loading and errors. The artwork is Lily
  (ZesCrew2)'s, in `screen/art/`: a glass orb in a ring, over a dark tint. While loading, what has come in stands in the
  orb as water, the ring's light turns, and rings of light grow out from behind it: under the tint, and not seen through
  the orb (a black disc is behind the water). All sizes are container units, so the orb is whole from 16 x 16 on; the
  text is beside it in banners, below it in larger movies (the two are centred together, and the pulses start from the
  orb wherever that puts it), and only a tooltip where there is no room. The text is on a pane of Aero glass, for when a
  ring goes by, and while loading its second line is never empty (bytes, else the percentage), so nothing jumps.
- **No file names** on the screens or in `reflashed-progress` messages: the movie is "Flash movie", and an error's
  leading path is cut (the console and `reflashed-state` keep it).
- **Play to loading is one orb**: the art is split in glass, triangle and shine (`orb-glass`, `orb-mark`,
  `orb-shine.svg`), so a click turns the triangle away inside the glass while water and light fade in. Each is an
  i-element: opacity and transform go on while the start blocks the page.
- **The water** rises with a `translateY` and has three waves on it (`art/wave.svg`, each sliding by one of its halves),
  so it moves while the player's start blocks the page. Asked to be jagged and Aero: sharp, uneven crests with a white
  edge, and bubbles from the bottom of the glass to the surface (`.deep` moves against `.level`, and `.fizz` clips at
  the surface). The glass thins while loading, or it greys the edge and dims the water. It must not loop to the eye:
  `scatter()` draws each wave's crests, length, pace and swell by lot, and a bubble's place anew as it sets out.
- **The glyphs were moved in the art**: the play triangle 1.6 of 77 to the left (between centring its box and its
  weight) and the X 0.85 up, so that both look centred in their orbs.
- **The art is inline SVG** (svgo, with `prefixIds`: they would all use the same ids), so a page's
  Content-Security-Policy cannot refuse it. Only the tint is a `data:` picture; without it the screen is black. It was a
  418 KB PNG: the WebP is 49 KB and no channel is more than 3 off, over black.
- At the start stage the water is drawn full, and the start waits 0.5 s (`FILL_MS`): where all is at hand, as in the
  extension, the screen would else be gone with the glass half full.
- Where the loading ends on the play button (`.landed`), the water runs out, the triangle springs back and the orb
  bounces and sends out a ring.
- `showLoading: false` takes away the loading screen only. Errors and the play button show.
- In the extension the player is on disk (`isPlayerLocal`): the water is the movie's download alone, empty to full. The
  userscript downloads the player as a website does (`ExtensionHost.remote`).
- **The numbers are real**: bytes of the movie (30%), bytes of the player (55%), then its start (15%, no finer steps: a
  browser does not say how far it is with compiling). Name, size, speed; "Waiting for another movie" when players start
  one after another. The turning light and the pulses are CSS transforms, which go on while the start blocks the page.
  The player's bytes are counted on `response.clone()`: Chrome still fills its cache of compiled code then (6.9 MB, as
  without). A compressed answer does not tell its real length; scripts/bundle.ts writes it into `WASM_BYTES`.
- The screen goes without a fade, once the movie has drawn its first frame. A fade begun when the movie starts is cut by
  that first frame, which can block the page for a second (sploder.net/make/plat.php): the screen could show again after
  it.
- A movie that starts by itself now loads the player beside the movie, not after it. Event `reflashed-progress` for
  pages with their own screen.
- About's last line breaks after "and/or" and ends left of the button's edge, as in the recording.

## Out of reach of the page's styles

- **A shadow tree for each** (`layer` in src/windows/context-menu.ts): the menu, its fading item, the dialogs and the
  Settings panel are each in a `<reflashed-window>` whose shadow tree has 7.css and ctxmenu.css as one shared style
  sheet object. `:host { all: initial !important }` beats the page's own `!important`, and the host is a popover, so the
  browser's top layer keeps it clear of transforms, filters, clipping and z-index around it (browsers without popovers:
  `display: contents` on the root element). Page rules such as `body p { text-align: justify }` (sploder.net) reached
  About before.
- The movie's element, SetVariable and the like, ExternalInterface and LocalConnection do not go through these trees.
- Outside the trees events have the host as their target and `document.activeElement` is the host: use `composedPath()`
  and the root's `activeElement`. Ids inside are as before; the host has the id with `-host`.
- **Content-Security-Policy**: the extension brings the sheets as a script, no longer by `insertCSS`, which does not
  reach shadow trees; inline styles in markup are set by script (`el`); where `data:` pictures are forbidden the tick,
  the X and the lists' arrow are drawn with gradients and clip paths (class `drawn`).
- **About's OK button** was Windows' classic one under 7.css's blue glow, and had no pressed state. In the recording
  (pictures 3018-3027) it has no glow and is 71 pixels wide (ours had become 75); pressed, its edges are flat and its
  text is a pixel right and down.
- Tests: a test compares the menu and the windows on a bare page with pages that have hostile rules, inherited styles, a
  transformed and blurred body and a strict policy.

## Windows' ding

- **About's sound.** Adobe's projector imports no `MessageBeep` or `PlaySound` and About is a plain `DialogBoxParamW`,
  so opening and closing are silent. The one sound is Windows' Default Beep for a click on the window that the dialog
  blocks: `Windows Ding.wav` of Windows 7's default scheme, from its start for each click. This is from the imports and
  Windows' rules. The file is Microsoft's: `native/build/windows-ding.sh` fetches it (hash checked), it is not
  committed, and without it there is no sound.
- capturetest's 8 kHz check measured from 500 ms after the request; with a real sound device the microphone starts
  later, so it waits for the first samples.

## The reduced context menu; no loading screen

- **Which menu a right-click opens** now follows Flash Player 32 (`CorePlayer::DoContextMenu`, `FindCustomContextMenu`,
  `AddCustomMenuItemsAS2`; platform/page/context_menu.c). We never looked at `Stage.showMenu`,
  `stage.showDefaultContextMenu`, an ActionScript 1 or 2 `menu` (AIR has no code for it) or the main movie's own menu
  when nothing is under the mouse, so such movies got the full menu. The nearest object with a menu, up through its
  parents, then the main movie's (version 7: only when nothing is under the mouse). `showMenu = false` hides the
  built-in items and keeps the movie's.
- **No menu at all over an ActionScript 1 or 2 button**, or a clip with `onRelease`: AIR sends the event to the
  ActionScript 3 object under the mouse and these have none. It goes to the nearest parent that has one.
- **Captions** as Flash's: `&` marks a letter (`&&` is one), names that belong to the player are refused (Settings,
  Print, Zoom, ...), at least 2 characters, at most 100, at most 15 items, a separator can come first in the menu.
  `tests/movies/menus.txt` has 50 right-clicks on 26 small movies; the items were compared by eye with the menus of
  Adobe's projector. Not there: `ContextMenu.link` and `clipboardMenu` (ActionScript 3).

- **No loading screen** (`showLoading: false`, Ruffle's `splashScreen: false`, "Loading screen" in the extension's
  settings) left a black box. As in Ruffle there is nothing now, the page shows through until the first frame; a
  click-to-play button and errors still show. The About box has the credits in place of the "Compatible with" line,
  above Adobe's text, and a link to reflashed.pages.dev (a new tab).

## Window colour

The `windowColor` option tints the glass of a window (`--accent`, src/windows/window.ts); the default stays Sky. The
sixteen names and RGB values in the settings are Windows 7's Window Color presets, as OpenGlass's
`ColorizationPresets.hpp` and komarugram's `glass.go` (measured on Windows) list them. Windows also gives each preset
its own intensity (alpha 0x52 to 0xA8); we use 0.4 for all, since Aero does not composite it as a plain overlay.

A site's `windowColor` comes before the visitor's by default (`siteWindowColor`), the reverse of every other option: a
site sets it to match its own looks. "Settings..." is Flash Player's own SWF panel with no Windows frame, so the colour
shows on About and Global Settings.

Inactive windows keep the colour, paler. DWMBlurGlass (`BackdropFactory.cpp`) recreates Aero's inactive glass with 40%
of the colour balance (0.032), the same afterglow (0.43) and a blur balance of 0.4 x 0.49 + 0.6 (0.80); komarugram
measured the same 0.6 + 0.4 x blur. komarugram also reports that the frame of an active window has another glass than a
frameless one; which numbers was not found, ours are DWMBlurGlass's for title bars.

Caption glow: Windows 7 puts a soft-edged rectangle behind a caption, about 60% white at most, 36% in an inactive window
(measured on Windows 7 captures and on a screenshot in Delphi Haven's posts on custom title bars, which also say it does
not follow the letters). 7.css's eight stacked `text-shadow`s outline them and are much whiter; windows.css and the
site's demo window replace them with a blurred pseudo-element. The site's rule needs `.demo.win7`, as 7.scoped.css loads
after site.css.

Nothing of the glow may leave the window, which Windows cannot draw outside of: a `clip-path` on the title's element
ends it at the title bar (6px of padding left of and below the text). The default Windows 7 theme has `TEXTGLOWSIZE` 12
for captions, by forum reports of aero.msstyles; no Microsoft page gives it.

The caption buttons are translucent, so the glass shows through, as on Windows. The active window's close button is red
but not quite opaque: in Windows 7 captures over blue and brown glass its middle differs by up to 25 of 255, so ours has
7.css's red fill (`--w7-wct_close-bg`) at 0.88 alpha; the white X stays solid.

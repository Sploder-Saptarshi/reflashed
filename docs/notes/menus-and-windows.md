# Menus and windows

The context menu, the Settings panel, Global Settings, About, and the start and loading screens. The menu and the
windows are meant to look and act as on Windows 7. They were measured from a recording of the Windows 7 projector (Flash
Player 13, 30 pictures a second) and from Adobe's version 32 projector under Wine.

## The context menu

### Which menu a right-click opens

This follows Flash Player 32 (`CorePlayer::DoContextMenu`, `FindCustomContextMenu` and `AddCustomMenuItemsAS2`; ours is
in `platform/page/context_menu*.c`):

- The nearest object with a menu counts, going up through its parents, and then the main movie's. In version 7 movies
  the main movie's menu is only used when nothing is under the mouse.
- `Stage.showMenu = false` and `stage.showDefaultContextMenu = false` hide the built-in items and keep the movie's own.
- AIR has no code for the `menu` property of ActionScript 1 and 2, so that is ours.
- If a movie listens for `rightMouseDown` (Flash Player 11.2 and later), no menu opens.
- AIR sends the event to the ActionScript 3 object under the mouse. An ActionScript 1 or 2 button, or a clip with
  `onRelease`, has none, so no menu opened over it at all. The event now goes to the nearest parent that has one.

Captions follow Flash's rules. `&` marks a letter, and `&&` is a plain one. Names that belong to the player (Settings,
Print, Zoom and others) are refused. A caption has 2 to 100 characters, a menu at most 15 items, and a separator may
come first.

`tests/movies/menus.txt` has 50 right-clicks on 26 small movies. The items were compared by eye with the menus of
Adobe's projector. ActionScript 3's `ContextMenu.link` and `clipboardMenu` are missing.

### How it works

AIR's View dispatches `MouseEvent.CONTEXT_MENU`. `InteractiveObject.onContextMenuEvent` then calls the menu's
`dispatchContextMenuSelect` and `display`, both of which are native functions of ours. MENU_SELECT goes to the menu, and
`display()` marks the menu for the page. A wrapper around `EventDispatcherObject::DispatchMouseEvent` notes whether
CONTEXT_MENU went out at all.

The page (`src/windows/context-menu.ts`) shows the movie's items, then the built-in ones that its ContextMenu leaves on:
Zoom In and Out, Show All, Quality, Play, Loop, Rewind, Forward and Back. The timeline items depend on the number of
frames of the root. Settings and About come last. A custom item that is chosen gets MENU_ITEM_SELECT.

**Zoom.** AIR's `Zoom100` is "100%" (scale mode `noScale`), and "Show All" is `DisplayList::Home`. At the start Show All
is ticked and Zoom Out is grey. After 100% that one is ticked. When zoomed in neither is, and Zoom Out works. Adobe's
does the same at each step.

**Print...** prints the picture on the stage. The canvas can only be read in the frame that drew it, so the frame loop
takes the picture after a redraw.

### How it looks

The tick is Windows' thin dark blue one, drawn as an SVG path, also under Quality, which has no radio dots. Separators
are 8 pixels high. Menus fade in, and the chosen item fades out alone after the menu has gone.

About and Global Settings open 320 ms after the click. In the recording the menu is gone at picture 2891, the chosen
item fades until 2898, and the first trace of the window is at 2901. The Settings panel takes 13 to 18 pictures there,
and needs its own time to load here anyway.

## The Settings panel

### It is Flash Player's own movie

We once had an HTML look-alike. Flash Player 35 carries its Settings panel as a small movie (compressed SWF 6, 215
x 138) inside the binary. `native/avm1/movies/copy_movies.py` copies it to `$W/avm1/settings.swf`, and
`scripts/bundle.ts` puts it among the assets. `src/settings/panel-movie.ts` plays it in a second player on top of the
movie, which gets the keys while it is up.

`copy_movies.py` adds one script in front of frame 1 that stands in for SettingsManager:

- `inputState` comes from FlashVars called `is_*`.
- Without `CheckVisibility` the movie ignores clicks, and without `System.security.escapeDomain` the line with the
  domain is empty.
- Every 20 ms it looks for an `AlertResponse`, and reports it as
  `getURL("http://reflashed-settings.invalid/ <answer>?...")`.
- The "?" button calls `getHelpURL`, which is `ASNative(2107, 99)` and doesn't exist in AIR. The button now calls
  `fwHelpPage`, a name of the same length, and the page opens Global Settings.

The panel is itself a player, and every player asks the panel for the visitor's choices. To break that circle, the
player owns the interface (`src/player/settings-panel.ts`) and `start()` is given it. `src/engine.ts`, where the script
begins, passes in `FlashSettings`, and the panel passes that on to its own player.

### Where it shows

Flash Player's code (`SettingsManager::CanDisplay` and `DoLayout`) centres the panel in the whole player area, not in
the stage, and always at its own size whatever the movie's scale mode. If the area is smaller than the panel, it doesn't
open, and a request for storage is then answered with "deny". The movie behind it is dimmed but keeps running.

`src/settings/` does the same with `#flash-settings`, which lies inside the player and covers the canvas with
`rgba(0,0,0,.5)`. The panel is at `floor((w - 215) / 2)`, `floor((h - 138) / 2)`, and a ResizeObserver keeps it there.
Pointer, wheel and key events stop at the overlay, a click on the dimmed movie gives the panel the focus back, and there
is no context menu. We checked it at 550x400 `showAll`, 800x300 `noScale`, 300x600 `exactFit`, 215x138 `noBorder` (where
the panel fills it) and 200x150 (no panel).

### What it stores

There is one record, laid out as SettingsManager keeps it, with limits for each site, "Remember", and the tab shown
last.

### Microphone and camera tabs

These follow what a browser allows:

- A browser only names its devices after it has permission. Until then the lists have a placeholder. `fwDevices`
  (`settings_code.py`) rebuilds the open tab's list once the names are known. Chrome's "(vvvv:pppp)" is cut off, and
  equal names are numbered.
- Opening the microphone tab asks nothing. A note in its empty corner says "Click here to test the microphone.", and a
  click asks. On the camera tab Adobe's own click on the preview does that. The note also says when the browser is
  waiting for an answer, blocks the device or finds none, or when the device is in use.
- Chrome ignores `deviceId: { ideal }` and opened the default device every time. A chosen device is therefore asked for
  with `exact`, and any other if it is gone.
- Flash looks for `defaultcamera` in lower case. We compared with `Camera`, so an earlier choice was never used. A
  choice now also reaches a running movie (`CameraInstanceManager::DefaultChanged`,
  `MicrophoneInstanceManager::DefaultChanged`, and `SettingChanged` for volume and echo).
- The panel and the movies share one permission and one open device (through `clone()` of the track), because cameras
  can often be opened only once in Firefox and on Windows.
- Everything the panel opened stops when its tab or the panel closes.

## Global Settings

In Flash Player this opened macromedia.com's `player_settings_<lang>`, which is a 404 today.

**With the extension** it opens the extension's options page. `options.globalSettings` goes through the page script and
the bridge to `openOptionsPage` in the background script. A movie can ask for it with `Security.showSettings`, so the
bridge only does it within 5 seconds of a trusted click or key, and once for each. The extension's own player page calls
it directly.

**Without the extension** it is a window of the player (`openGlobal` in `src/settings/`). Choices for the whole site are
`opts` in the record `reflashed.settings:<origin>`. The visitor's choice comes before the element's, and that before the
page's. If nothing was chosen, nothing changes. Stored Data covers what Adobe's Website Storage and Website Privacy
pages did, and Delete needs a second click.

This window has every player option that the options page has, and a test compares the two, so add a new option to both.
The section "Where" is left out, since it says on which sites the player works at all. All tabs lie in one grid cell,
which gives the window the height of the fullest one.

**The userscript's** settings page is the extension's (`extension/src/options.html`, `src/options-page/`), built into
our site as `settings.html`. The manager stores the settings with `GM_setValue`. The userscript only accepts changes
from that address, and not from a frame, because any other page could send the same request.

## About

About has the layout of Adobe's dialog template (500 x 117, MS Sans Serif 8, a classic OK button). The icon is our own
drawing. The first line adds "(Reflashed)", the credits stand above Adobe's text, and a link opens reflashed.pages.dev
in a new tab. The last line breaks after "and/or" and ends left of the button, as in the recording.

The OK button there (pictures 3018 to 3027) is 71 pixels wide and has no glow. When pressed, its edges are flat and its
text moves a pixel right and down.

**The ding.** Adobe's projector imports neither `MessageBeep` nor `PlaySound`, and About is a plain `DialogBoxParamW`,
so it opens and closes silently. The one sound is Windows' Default Beep when you click the window that the dialog
blocks. In Windows 7's default scheme that is `Windows Ding.wav`, played from the start for each click. The file is
Microsoft's and isn't committed. `native/build/windows-ding.sh` fetches it and checks its hash. Without it there is no
sound.

## How the windows behave

The code is in `src/windows/`.

- **Dragging.** The title bar moves a window with the left button, and Escape puts it back. Part of the title bar always
  stays on the page. Until it is dragged, a window stays in the middle of the player. A smaller page pushes it in, and a
  larger one gives it its place back.
- **Focus.** Tab stays inside, and the focus returns to the movie afterwards.
- **Modal to the player only**, as Adobe's is. A click on the covered movie makes the frame blink. The rest of the page
  is like another program: it gets its clicks and keys, and the window's frame turns inactive, as it also does when the
  browser loses the focus.
- **Hovering.** Windows 7 lights the X under the pointer in an inactive window too. 7.css doesn't, so `windows.css` does
  it.
- **Selecting text.** Nothing in the menu and the windows can be selected, except in fields. Dragging or double-clicking
  in the movie selects nothing on the page. The text of the player's error message can be selected.
- **Opening and closing** (`animation.ts`). Perspective, scale and opacity were fitted to each frame of the recording. A
  window opens in 265 ms from 0.925 of its size, tilted, and fades in quickly. It closes in 250 ms to 0.948, tilted the
  other way, and fades late. With prefers-reduced-motion there is no animation. The page behind isn't darkened.

## Aero glass

### The formula

Windows 7 adds up three things in sRGB bytes: the background, blurred by a Gaussian of deviation 3 (49%), the window
colour times the brightness of that blur (43%), and the colour itself (8%). These are the balances it writes at its
default intensity. The sources are DWMBlurGlass's `AeroBackdrop`, komarugram's measurements, and OpenGlass for the
deviation.

In Chromium an SVG filter in `backdrop-filter` computes exactly this, to the byte (`src/windows/glass.ts`). Safari and
Firefox accept `url()` there but draw nothing, so they get CSS filters and a tint fitted to the formula, a few levels of
255 off. Browsers without `backdrop-filter` get an opaque frame.

The filter has to be on the animated element itself. On a child, an opacity below 1 above it would hide the page from
it.

**The streaks** are 7.css's imitation of a bitmap in Windows' theme. They stay on the screen, and follow the window
sideways by an eighth of the distance between its middle and the screen's, as komarugram measured. The demo page's
window stands still in the middle, so its streaks don't move.

### Window colour

The `windowColor` option tints the glass; the default is Sky. The sixteen names and RGB values are Windows 7's Window
Color presets, as OpenGlass's `ColorizationPresets.hpp` and komarugram's `glass.go` list them. Windows also gives each
preset an intensity (alpha 0x52 to 0xA8). We use 0.4 for all, since Aero doesn't composite it as a plain overlay.

A site's `windowColor` comes before the visitor's by default (`siteWindowColor`), unlike every other option, because a
site sets it to match its own looks. The colour shows on About and Global Settings. The Settings panel is Flash Player's
own movie and has no Windows frame.

### Inactive windows, captions and buttons

**Inactive windows** keep the colour but are paler. DWMBlurGlass (`BackdropFactory.cpp`) uses 40% of the colour balance
(0.032), the same afterglow (0.43) and a blur balance of 0.4 x 0.49 + 0.6 (0.80), and komarugram measured the same.
komarugram also reports that an active window with a frame has a different glass from one without. We didn't find those
numbers, and use DWMBlurGlass's for title bars.

**The caption's glow** in Windows 7 is a soft-edged rectangle behind the text. It doesn't follow the letters. It is
about 60% white at most, and 36% in an inactive window (measured on captures of Windows 7 and on a screenshot in Delphi
Haven's posts about custom title bars). 7.css outlines the letters with eight stacked `text-shadow`s, which is much
whiter. `windows.css` and the demo's window use a blurred pseudo-element instead. The site's rule needs `.demo.win7`,
because 7.scoped.css loads after site.css.

Windows can't draw outside a window, so a `clip-path` on the title ends the glow at the title bar. The default theme's
`TEXTGLOWSIZE` for captions is 12, according to forum posts about aero.msstyles. We found no page of Microsoft's that
says so.

**The caption buttons** are translucent. The active window's close button is red but not quite opaque: over blue and
brown glass its middle differs by up to 25 of 255. Ours has 7.css's red (`--w7-wct_close-bg`) at an alpha of 0.88, with
a solid white X.

## Keeping the page's styles out

Rules such as `body p { text-align: justify }` on sploder.net used to reach About. Now the menu, its fading item, the
windows and the Settings panel are each in a `<reflashed-window>` with a shadow tree of its own
(`src/windows/layer.ts`), where 7.css and our style sheet are one shared object. `:host { all: initial !important }`
beats even the page's own `!important`. The host is a popover, so the browser's top layer keeps it clear of transforms,
filters, clipping and z-index around it. Browsers without popovers get `display: contents` on the root element.

- Outside the trees, events have the host as their target, and `document.activeElement` is the host. Use
  `composedPath()` and the root's `activeElement`. A host has the id of its window with `-host` added.
- With a strict Content-Security-Policy, the extension brings the style sheets as a script, since inserted CSS doesn't
  reach shadow trees. Inline styles are set by script. Where `data:` pictures are forbidden, the tick, the X and the
  lists' arrow are drawn with gradients and clip paths (class `drawn`).
- The movie's element, SetVariable, ExternalInterface and LocalConnection have nothing to do with these trees.

**Fonts** are the exception to shadow trees: a page's `@font-face` applies inside them. frutigeraeroarchive.org declares
a web font named "Segoe UI", which set our title bars in it. So our style sheets ask first for names of our own, which
stand for the installed fonts by `local()` (`src/common/ui-fonts.ts`), and then for the installed names, for browsers
that refuse `local()`.

Custom properties come through too, from the page's root, so the ones that only a script sets on a window are first set
to nothing. The start and loading screens are in the element's own tree, where `.ov { all: initial }` stops what the
page's element would hand down.

A test compares the menu and the windows on a bare page with pages that have hostile rules, inherited styles, a
transformed and blurred body, and a strict policy.

## The start and loading screens

One screen (`drawScreen` in `src/element/screen/`) serves for the play button, for loading and for errors. The artwork
in `screen/art/` is by Lily (ZesCrew2): a glass orb in a ring over a dark tint.

### Loading

The orb fills with water as the download comes in. The numbers are real: the movie's bytes are 30%, the player's 55%,
and starting it 15%, in one step, because browsers don't say how far they are with compiling. The text gives name, size
and speed, or "Waiting for another movie": players start one after another, because each needs hundreds of MB while it
does.

- The player's bytes are counted on `response.clone()`, so Chrome still fills its cache of compiled code. A compressed
  answer doesn't tell its real length, so `scripts/bundle.ts` writes it into `WASM_BYTES`.
- In the extension the player is on disk (`isPlayerLocal`), so the water stands for the movie alone. The userscript
  downloads the player, as a website does (`ExtensionHost.remote`).
- When the start begins, the water is drawn full and the start waits 0.5 s (`FILL_MS`). If everything is at hand, as in
  the extension, the screen would otherwise go with the glass half full. Another movie may start during that wait.
- The screen goes without a fade once the movie has drawn its first frame. That frame can block the page for a second
  (sploder.net/make/plat.php). A fade that began earlier would be interrupted, and the screen could come back after it.
- A movie that starts by itself loads at the same time as the player.
- Pages with a screen of their own can use the event `reflashed-progress`. Neither the screens nor that event say file
  names: the movie is "Flash movie", and the path at the start of an error is cut. The console and `reflashed-state`
  keep it.

`showLoading: false` (Ruffle's `splashScreen: false`, "Loading screen" in the extension's settings) removes only the
loading screen, and the page shows through until the first frame. The play button and errors still show.

### The artwork

- Sizes are in container units, so the orb is whole from 16 x 16 pixels on. The text is beside it in banners and below
  it in larger movies, and becomes a tooltip where there is no room. It stands on a pane of glass, so that it can be
  read when a ring passes behind it. Its second line is never empty while loading, so nothing jumps.
- The starting player blocks the page, so whatever should go on moving then has to be animated with `opacity` and
  `transform` alone. That holds for the turning light, the pulses, the waves and the rising water.
- The orb is split into glass, triangle and shine (`orb-glass.svg`, `orb-mark.svg`, `orb-shine.svg`). A click turns the
  triangle away inside the glass while water and light fade in. If loading ends on the play button (`.landed`), the
  water runs out, the triangle springs back, and the orb bounces and sends out a ring.
- The rings of light grow from behind the orb, under the tint. A black disc behind the water keeps them from showing
  through.
- The water should not visibly repeat. `scatter()` draws crests, length, pace and swell of each wave at random, and
  gives each bubble a new place when it sets out. The glass gets thinner while loading, or it would dim the water.
- The triangle is moved 1.6 of 77 to the left, between the centre of its box and that of its weight, and the X is moved
  0.85 up. Both look centred that way.
- The art is inline SVG, so no Content-Security-Policy can refuse it. Only the tint is a `data:` picture, and without it
  the screen is black. As WebP it is 49 KB instead of 418, and no channel is more than 3 off.

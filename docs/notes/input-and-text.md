# Input and text

AIR for iOS expects a touch screen with a soft keyboard. This file is about giving movies a mouse, a keyboard, a caret
and a focus that work as in Flash Player.

## The stage on dense displays

On an iPad, the stage is as many pixels wide as the screen. A `noScale` movie then shows at 1/devicePixelRatio of its
size in the top left corner, which is what happened to Sploder's game creators on phones. Flash Player in a browser
keeps the stage in CSS pixels and only draws it with all the pixels of the display.

The core can do that through `CorePlayer::SetContentsScaleFactor` (`DisplayList::UpdateMovieLayout` divides by it), but
AIR for iOS never calls it. `platform/page` calls it before the first frame and after a resize.
`Stage.contentsScaleFactor` is then devicePixelRatio, as in Flash. A movie may first see its own size, and then the
element's in `Event.RESIZE`.

Coordinates passed to `reflashed_mouse(type, x, y, buttons)` (`platform/page/mouse.c`) are pixels of the drawing buffer.
After a resize, `DisplayList::Invalidate` makes `noScale` stages redraw.

Below a ratio of 1 (a page zoomed out) the player keeps one pixel to a CSS pixel and the browser scales the picture
down. The app descriptor asks for "high" resolution on every display: with "standard", which we gave on a 1:1 display,
`+[CTUtilities scale]` stayed 1 there, and a later zoom left the movie at its old size in part of the element.

The ratio changes when the visitor zooms the page or moves the window to another screen. An iPad's never does, so AIR
asks for it once: `+[CTUtilities scale]` keeps the first answer, and its view hands it to the layer once. After a zoom
the movie was drawn with the old number of pixels, and blurred. `ir-patches.txt` now makes AIR ask each time, and
`fw_resize` tells the layers (`rescaleTo:`).

## Mouse

`mouse.c` drives the entry points of `coreplayer::View` for the left, right and middle button.

- **Near misses.** AIR takes a press near an object for one on it, as fingers need (`ProximalHitInfo` in
  `DisplayList::HitButton`, 40 times the display scale). Flash Player doesn't, so `ir-patches.txt` sets the radius to 0.
- **Clicks without movement.** A click where the mouse already is sends no `mouseMove`.
- **Buttons.** On iOS, `DisplayList::ButtonFocusSet` skips the events of four button types. `ir-patches.txt` puts them
  back.
- **Right-click.** The movie keeps running under the menu but gets no input. If a movie listens for `rightClick`, it
  gets the click and no menu shows (Run 3).

### A press while a frame is due

A press runs the clip's `onMouseDown`, then a step of the player (`DoPlay(true, false)`), and then presses the button
under the mouse. If a frame is due during that step, its button update rolls over a button that `onMouseDown` has only
just shown, and the same press clicks it. Flash Player does this too (in 4 of 4 runs of such a movie at 120 fps, and
never at 12), but its frame timer is punctual, so a frame is rarely overdue. Ours waits for the browser's next animation
frame. As a result, conversations in PSA Mission answered themselves twice (Ruffle has the same bug, issues 23342 and
18635).

So `mouse.c` runs a frame that is due before a left press, with the same call as the timer (`DoPlay(true, true)`). In
`tests/player/mouse.spec.ts`, which presses at 16 places between frames, about one press in five clicked the new button
without this, and none of 80 with it.

A frame that is long overdue does click the new button in Flash. We froze Adobe's debug projector (Linux,
`shownbutton.swf`) with SIGSTOP, pressed the button, and let it go on. After 100, 300 and 1000 ms the press clicked the
new button in 8 of 8 runs each, and after 0 ms in 1 of 8. Here we differ: after 1000 ms ours never clicks it, and after
100 or 300 ms only sometimes. We left it so, because in a browser such delays are mostly caused by the page and by us,
not by the movie.

### Leaving the player

When the mouse left the player, nothing told the movie. There was no `Event.MOUSE_LEAVE`, `mouseOut` or `onRollOut`, and
buttons stayed lit. The page now sends `View::CancelCapture(true)` once (`reflashed_mouse` type 8), even in the middle
of a drag, as Flash Player 32 does. An ActionScript 2 button then gets `onReleaseOutside` right away. Lifting a finger
doesn't count as leaving.

A test compares every event of a drag with Adobe's trace. For ActionScript 2 they are identical. In ActionScript 3 one
`mouseMove` names the stage where Flash names the root, when the dragged object arrives under the pointer in that same
move.

A dragged object waits at the edge while the pointer is outside. If the button is released outside, `startDrag` carries
on when the pointer returns, unless the movie stops it somewhere other than in the button's own `mouseUp`. Sploder's 3D
creator behaves like this, and looks the same in Adobe's player.

### The wheel

AIR has no `View::MouseWheel`, so `mouse_wheel.c` does what Flash Player would:

- In ActionScript 3, `MouseEvent.MOUSE_WHEEL` goes to the object under the mouse, or else to the root.
- In ActionScript 2, listeners of `Mouse` get `onMouseWheel`, with the clip under the mouse as second argument
  (`SObject::GetOwnerThread` of `DisplayList::HitTest`).
- Text fields scroll in both languages. ActionScript 2 fields have no DisplayObject, so the wheel goes to their
  RichEdit.
- `TextField.mouseWheelEnabled` is a stub in AIR that always says false. `mouse_wheel.c` keeps it, and it is on unless
  turned off.

One notch is 3 lines, and 100 pixels in Chrome. `input/pointer.ts` carries over what is left of a line, so the factor
has to be exactly 3 / 100, or turning back starts with 2 lines.

### Cursors

AIR never asks for a cursor, so `View::CalculateCursor` runs after each mouse event and the page sets the CSS cursor
(hand or I-beam). `Mouse.registerCursor` and its relatives are stubs in AIR for iOS. `platform/page/movie_cursors.c`
keeps the registry, and the page shows the pictures as `url()` cursors. `Mouse.hide()` hides the pointer.

## Keyboard and focus

A touch device has no key state and is always active. Here `Key.isDown`, `isToggled`, activate and deactivate,
`keyLocation` and the layout's key codes come from the page (`key_state.c`, `keyboard_events.py`). AIR for iOS makes
`CTPlayer::IsKeyDown` return false, so `Key.isDown` was never true. The page now keeps the set of held keys, and clears
it when it loses the focus.

- `View::HandleKeyPress` sends copy, cut, paste and selectAll to a focused object that isn't a text field, but never
  when nothing has the focus.
- Text can come without a key (mode bit 16, like WM_CHAR on Windows). This is for input methods, and for characters
  outside the BMP, which arrive one UTF-16 unit at a time.
- A dead key (bit 17) has a `keyDown` and no text. Browsers don't tell the page its character, so the one of the US
  layout is used.
- Browsers only offer input methods and phone keyboards on something editable. While a Flash text field has the movie's
  focus, an invisible textarea has the page's (`becomeFirstResponder` of UITextField, `textInput` in `src/player/`).
  Only on Android are words shown while you compose them. This was tested with Chromium's composition events, not on a
  phone or a Mac.
- During the first frames the window has the focus, as in the projector.

## Text fields

AIR for iOS leaves the caret, the selection and the keys to a native UITextField that it lays over the Flash field. Our
UIKit had none, and clicking an input field stopped the player. `apple/UIKit/UITextField.m` now has UITextField and
UITextView. They only store text, selection, delegate, font and colour. The browser's keys go to the Flash field itself,
through `reflashed_key` (`CTPlayer::PostKeyboardEvent`), as in the desktop player.

`native/retarget/text_selection.py` inserts calls to `platform/script/text_drawing.c` into `RichEdit::Draw`, at the
places where Flash Player 35 draws the caret and the selection. The same file gives `HandleKeyPress` the keys of the
Windows player, and implements `PlatformEClipboard` on top of the page's clipboard. Held keys repeat.

**The caret.** AIR for iOS never blinks it, because `CTPlayer::BlinkCursor` is empty and nothing calls
`ResetBlinkingCursor`. A field that loses the focus isn't redrawn either, so two fields could show a caret.
`platform/script/text_caret.c` does what Flash Player 35 does. Each state lasts 600 ms (more than 34 ticks of 1/60 s;
the version 32 projector measures the same), a key or a press in the field lights it again, and `OnFocus` ends with
`SObject::Modify`. The timer only runs while a field has the focus, whatever the movie's frame rate.

**The Edit menu.** AIR's `View::RightMouseDown` still has the desktop's rules. A right press on a selectable field
without the focus gives it the focus and the caret, and shows no menu. On a focused field Flash shows Cut, Copy, Paste,
Delete, Select All, Settings, Global Settings and About. A password field has no Cut or Copy, a read-only one only Copy
and Select All, and one that isn't selectable gets the normal menu.

On Linux the items of a ContextMenu show there too. On Windows they don't, and we follow Windows. Paste stays enabled as
long as the page may read the clipboard, since it can't know beforehand whether that is empty. Print is missing from
this menu.

## Drawing device text

Device text goes through `CGContextShowGlyphsWithAdvances`. AIR asks for fonts by name and reads their TrueType tables;
`src/player/text/fonts.ts` answers, in this order:

1. The page's own fonts.
2. AIR's fallback names (what it tries for a character that a font lacks): one system font for the page's language.
3. Arial, Times New Roman and Courier New: the tables of the Liberation fonts (`src/assets/fonts`, SIL OFL), which have
   the same metrics. Where the real font is installed, its glyphs are drawn.
4. Any other installed family: `system-fonts.ts` makes tables with the widths that canvas measures, and `glyphs.ts`
   draws its text with `fillText`. A page cannot read a font's file without asking for permission.
5. Else the Liberation font that fits the name best.

Installed fonts differ from machine to machine, as they do under Flash Player.

Layout is that of Flash Player on Windows, measured with its projector under Wine (Latin, Chinese, Japanese and Korean;
Wine has no fallback fonts for other scripts): every advance is a whole number of pixels at the font's size, ascent and
descent are the `OS/2` table's Windows metrics rounded to pixels, and the leading is 0. AIR for iOS keeps fractions in
advances and rounds them only for spaces; `native/platform/script/device_advance.c` answers yes for every character. AIR
also has a table of iOS family names, and loses bold and italic for any other family: `font_style.c` adds them to the
name.

Letters of Indic, Hebrew, Arabic, Myanmar and Khmer text are shaped and ordered by the system, as on Windows. What Flash
hands to `ExtTextOut` there (logged with `WINEDEBUG=+relay`), and `glyphs.ts` to `fillText`: a line with a right-to-left
or a Latin letter whole, another one with such letters word by word, split after spaces and hyphens. Flash passes no
advances: the text is as wide as the system makes it, while the field is as wide as the sum of the single characters. So
it can be wider than its ink. Where our Liberation outlines stand in for Arial, such text goes to the system too.

Flash's advances are hinted ones, which canvas does not give: a letter can be a pixel narrower here.

Three traps, if you work on this:

- `CGFontCopyTableTags` has to return raw tag numbers, because AIR looks for 'glyf' and 'CFF '.
- CoreGraphics's contexts can be BGRA (`(info & 0x7000) == 0x2000`). Forgetting that once made blue text orange.
- `roundf`, `round` and `ldexp` in `c-library/math.c` are written out by hand. Written naturally, the compiler turns
  them into calls to themselves, which recurse for ever.

Display objects that aren't on the stage still have a display, so geometry, text measurement and hit tests work before
`addChild`.

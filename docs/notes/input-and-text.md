# Input and text

Keyboard, mouse, cursors, focus, text fields, fonts.

## Mouse, wheel, stage size, device text

**Dense displays.** "high" resolution alone makes the stage as many pixels wide as the drawing buffer, as an iPad app's
is, so a noScale movie showed at 1/devicePixelRatio of its size in the top left corner (sploder's game creators on a
phone). Flash Player in a browser keeps the stage in CSS pixels and draws it with all of the display's. The core has
that in `CorePlayer::SetContentsScaleFactor` (`DisplayList::UpdateMovieLayout` divides by it), which AIR for iOS never
calls: platform/page calls it before the movie's first frame and after a resize. `Stage.contentsScaleFactor` is then
devicePixelRatio, as in Flash. A movie may first see its own size, then the element's in Event.RESIZE.

**Input and stage.** `reflashed_mouse(type, x, y, buttons)` (platform/page/mouse.c) drives coreplayer::View's
Mouse*/RightMouse*/ MiddleMouse* entry points; coordinates are drawing-buffer pixels (the bundle asks for AIR's "high"
display resolution when devicePixelRatio > 1, as a Retina iPad). Cursor: AIR never asks, so View::CalculateCursor runs
after each mouse event and the page sets the CSS cursor (hand, I-beam). Resize: UIKit autoresizing in apple/fw and
DisplayList::Invalidate after a resize (noScale stages redraw). Wheel: AIR has no View::MouseWheel; mouse_wheel.c does
Flash Player's part: MouseEvent.MOUSE_WHEEL to the object under the mouse (HitButton, else the root), AS2 `Mouse`
listeners' onMouseWheel through CorePlayer::InvokeListenerScripts, and TextField scrolling. TextField.mouseWheelEnabled
is a stub (false) in AIR: kept in mouse_wheel.c (on unless turned off). A notch is 3 lines and 100 px in Chrome:
input/pointer.ts keeps what is left over of a line, so the factor has to be exact (3 / 100), or a turn back starts with
2 lines.

**Text.** Device text draws through CGContextShowGlyphsWithAdvances: `glyphs.ts` renders TrueType outlines from the
Liberation fonts (`src/assets/fonts`, SIL OFL; Arial/Times/Courier metrics) into wasm memory. CGFontCopyTableTags must
return raw tag numbers (AIR checks for 'glyf'/'CFF '). roundf/round/ldexp in c-library/math.c compiled to calls to
themselves (infinite recursion hidden by the 60 KB stack): written out.

## Text colour; Key.isDown

- **Text colour.** CoreGraphics glyphs() drew red and blue swapped into BGRA contexts (`(info & 0x7000) == 0x2000`): the
  settings movie's blue text was orange. Fixed in apple/CoreGraphics/CoreGraphics.m.
- **SMBZ spacebar (Key.isDown).** AIR iOS stubs `CTPlayer::IsKeyDown` to return false (no hardware keyboard), so AS2
  `Key.isDown` was never true. `platform/page/key_state.c` overrides it (`weak-symbols.txt`) with `host_key_down`, a set
  of held key codes that src/player/ keeps from keydown/keyup (cleared on blur). SMBZ now continues on space.

## Input text fields

Clicking an input TextField (stick-rpg's name field) stopped the player: AIR's TextEditController (CTTextEditController,
the iOS soft-keyboard editor) puts a UITextField or UITextView over the field, and our UIKit had neither (stubgen's
placeholder answered alloc only). `apple/UIKit/UITextField.m` now has both (UITextView a subclass of UITextField) as
UIViews that keep text, selection, delegate, font and colour and accept the editor's settings. Nothing more is needed:
the browser's keys reach the Flash text field through reflashed_key (CTPlayer::PostKeyboardEvent), as on the desktop
player.

## Text fields, the Edit menu, right-click, cursors

Reference: Flash Player 32 projectors, the Linux one on Xvfb and the Windows one under Wine (see HOWTO).

**Text fields** (stick-rpg). AIR for iOS leaves the caret, the selection and the keys to UITextField.
native/retarget/text_selection.py puts calls to platform/script/text_drawing.c into RichEdit::Draw where FP35 draws
them; the same file gives HandleKeyPress the Windows player's keys and implements PlatformEClipboard over the page's
clipboard. Held keys repeat.

**The caret.** AIR for iOS never blinks it (CTPlayer::BlinkCursor is empty, and nothing calls ResetBlinkingCursor), and
RichEdit::OnFocus does not redraw the field that loses the focus, so two fields could show a caret.
platform/script/text_caret.c does what Flash Player 35 does: 600 ms a state (more than 34 ticks of 1/60 s; the 32
projector measures the same), lit again by a key or a press in the field, and OnFocus ends with SObject::Modify. The
timer runs only while a field has the focus, whatever the movie's frame rate.

**The Edit menu.** AIR's View::RightMouseDown still has the desktop rules: a right press on a selectable field without
the focus gives it the focus and the caret, and no menu shows; on the focused field Flash shows Cut, Copy, Paste,
Delete, Select All, Settings, Global Settings, About. Password: no Cut or Copy. Read-only: only Copy and Select All.
Non-selectable: the normal menu. A ContextMenu's own items show there on Linux but not on Windows; we follow Windows.
Paste stays enabled when the page may read the clipboard, as a page can't know beforehand that it is empty. The normal
menu gained 100% and Global Settings (opens the same panel). Missing: Print.

**Right-click.** The movie keeps running under the menu but gets no input (3d_rainbow). A movie with a rightClick
listener takes the click and no menu shows (Run 3).

**Cursors** (SonicSpindrift: uncaught error at start). Mouse.registerCursor and friends are stubs in AIR iOS;
platform/page/movie_cursors.c keeps the registry and the page shows url() cursors. Mouse.hide() had never hidden the
pointer.

## Keyboard, focus, mouse, buttons

**Keyboard and focus.** A touch device has no key state and is always active. Key.isDown, isToggled,
activate/deactivate, keyLocation and the layout's key codes come from the page (key_state.c, keyboard_events.py).
View::HandleKeyPress sends copy, cut, paste and selectAll to a focused object that is not a text field, never without a
focus.

- Text without a key (mode bit 16, Windows' WM_CHAR): input methods, characters outside the BMP one UTF-16 unit at a
  time.
- A dead key (bit 17) has a keyDown and no text. The page is not told its character: the US layout's is used.
- A browser only offers input methods and phone keyboards on an editable element. An invisible textarea has the page's
  focus while a Flash text field has the movie's (UITextField becomeFirstResponder, src/player/ `textInput`). Only on
  Android are words shown while being composed. Tested with Chromium's composition events, not on a phone or a Mac.

**Mouse.** AIR for phones takes a press near an object for one on it (ProximalHitInfo in DisplayList::HitButton, 40
times the display scale). Flash Player has no such thing: the radius is 0 now (`ir-patches.txt`). A click where the
mouse already is sends no mouseMove.

**A press and a due frame.** A press runs the clip's onMouseDown, then a step of the player (`DoPlay(true, false)`),
then presses the button under the mouse. If a frame is due in that step, its button update rolls over a button that
onMouseDown has just shown, and the same press clicks it. Flash Player does this too (4 of 4 runs of such a movie at 120
fps, none seen at 12): its frame timer fires on time, so a frame is rarely overdue. Ours waits for the browser's next
frame, so `mouse.c` runs a due frame (`DoPlay(true, true)`, the timer's own call) before a left press. PSA Mission
conversations answered themselves twice without it (ruffle issues 23342 and 18635). **A frame long overdue does click
the new button in Flash**: with Adobe's debugger projector (Linux, `shownbutton.swf`) frozen with SIGSTOP, the button
pressed, and SIGCONT after the delay, the same press clicked it in 8 of 8 runs at each of 100, 300 and 1000 ms, and in 1
of 8 at 0 ms. So that is no bug of ours, and the call is only for our frames waiting up to one browser frame (about 16
ms) after they fall due. We differ: after 1000 ms we do not click, and after 100 or 300 ms only sometimes. Left so,
because in a browser such delays are mostly the page's and ours, not the movie's. `tests/player/mouse.spec.ts` holds the
page's clock (`page.clock`) and presses at 16 places between frames: without the call in `mouse.c` about one press in
five clicked, with it none of 80.

**Buttons and Tab.** DisplayList::ButtonFocusSet skips the events of four button types on iOS; `ir-patches.txt` puts
them back.

## Focus at the start

**Focus.** The window of the first frames is focused as in the projector. Off-stage display objects have a display
(geometry, text measurement and hit tests work before addChild).

## The mouse wheel in ActionScript 2

**The mouse wheel in AS2**: text fields did not scroll at all, since they have no DisplayObject and the wheel stopped
there; now it goes to the field's RichEdit in both languages. `Mouse` listeners get the clip under the mouse as second
argument (`SObject::GetOwnerThread` of `DisplayList::HitTest`).

## A drag that leaves the player

- **The mouse leaves.** Nothing told the movie: no `Event.MOUSE_LEAVE`, `mouseOut` or `onRollOut`, and hover states
  stayed. It is `View::CancelCapture(true)` (reflashed_mouse type 8), sent once on leaving, also in the middle of a
  drag, as Adobe's Flash Player 32 does (then an AS2 button gets `onReleaseOutside` at once). Not for a lifted finger. A
  test compares every event of a drag with that player's trace: AS2 is identical; in AS3 one `mouseMove` names the stage
  where Flash names the root, when the dragged object arrives under the pointer in that same move.
- A dragged object waits at the edge while the pointer is outside, and after a release outside `startDrag` goes on when
  the pointer comes back, if the movie stops it only in a button's own mouseUp. sploder.net's 3D creator does that; the
  same drag in Adobe's player gives the same pictures.

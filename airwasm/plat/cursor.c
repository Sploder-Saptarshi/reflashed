/* The mouse cursor. AIR for iOS has none (CTPlayer::SupportsCursor and UpdateCursorImpl return false); the desktop
   player's PlatformPlayerBase::UpdateCursorImpl shows these WindowCursorType values: 2 pointing hand (buttons, links),
   3 open hand, 4 I-beam (text), 6 hidden (Mouse.hide); anything else is the arrow. tools/air/weaken.txt makes AIR's
   two definitions weak; the page sets the element's CSS cursor (host_cursor in web/airhost.js). */
void host_cursor(int type);
_Bool _ZN8CTPlayer14SupportsCursorEv(void *player) { (void)player; return 1; }
_Bool _ZN8CTPlayer16UpdateCursorImplE16WindowCursorType(void *player, int type) { (void)player; host_cursor(type); return 1; }

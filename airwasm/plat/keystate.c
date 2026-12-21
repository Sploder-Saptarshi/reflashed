/* Key.isDown (AS2) and other "is this key held" queries: Flash Player asks the platform (CTPlayer::IsKeyDown), and AIR
   for iOS answers false for every key, since a touch device has no keyboard state to read. Here the page keeps the
   state of each key code from the DOM's key events (airhost.js keyState: Flash key codes are the browser's keyCode
   values, 32 the space bar, 65 'A', 37-40 the arrows), and this answers from it. weaken.txt makes AIR's copy weak. */
int host_key_down(int code);
_Bool _ZN8CTPlayer9IsKeyDownEib(void *player, int code, _Bool b) { (void)player; (void)b; return host_key_down(code) != 0; }

// The mouse cursor: cursor.c for the player's own, movie_cursors.c for Mouse.registerCursor's
#pragma once

void reflashed_cursor_show(int type);  // a WindowCursorType. mouse.c calls it after every mouse event
void reflashed_cursor_use(int movies_cursor);  // the movie's own, by its number; -1: the player's
void reflashed_cursor_refresh(void);  // its image has changed

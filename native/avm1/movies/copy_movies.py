"""Copies two movies that are built into Flash Player 35 out of its program, for the player to play.

  python3 -I copy_movies.py <Flash Player 35's arm64 program> <folder>

global.swf makes ActionScript 2's globals: Math, String, MovieClip, setInterval... CorePlayer::InitGlobalObject plays it.
AIR for iOS left it out (InitGlobalsWithoutScript); native/platform/script/avm1.c plays it instead.

settings.swf is the Settings window: Display, Privacy, Local Storage, Microphone and Camera, in all languages. It gets the
code in settings_code.py, and says Reflashed for Adobe Flash Player.

They are Adobe's: they go to the work folder, never into the repository.
"""

import os
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import settings_code

DO_ACTION = 12
LONG_TAG = 63  # the length follows in a word of its own
MOST_BYTES = 1 << 22


def movies_in(program):
    """All movies in the program, decompressed"""
    for match in re.finditer(rb'[FC]WS', program):
        start = match.start()
        size = int.from_bytes(program[start + 4 : start + 8], 'little')
        if not 1000 < size < MOST_BYTES:
            continue
        body = program[start + 8 : start + size]
        if match[0] == b'CWS':
            try:
                body = zlib.decompressobj().decompress(program[start + 8 : start + 8 + 2 * size], size - 8)
            except zlib.error:
                continue
        yield b'FWS' + program[start + 3 : start + 8] + body


def movie_with(movies, *texts):
    """The one movie that has all these texts"""
    found = [movie for movie in movies if all(text in movie for text in texts)]
    if len(found) != 1:
        sys.exit('copy_movies: %d movies have %r' % (len(found), texts))
    return found[0]


def renamed(settings):
    """With our name in the title, in every language. Texts keep their length, so nothing in the movie moves."""

    def rename(title):
        before, after = title.groups()
        if not before and not after:  # the bare name is the title of a native dialog, which is never shown
            return title[0]
        return (before + b'Reflashed' + after).ljust(len(title[0]) - 1) + b'\0'

    settings, count = re.subn(rb'([^\0]*)Adobe Flash Player([^\0]*)\0', rename, settings)
    if count < 30:
        sys.exit('copy_movies: only %d titles' % count)
    return settings


def with_help_page(settings):
    """The help button calls getHelpURL, a native function that AIR lacks, for pages that are gone. Now it calls
    settings_code.py's fwHelpPage, a name of the same length"""
    call = b'_parent\0\x1c\x96\x0c\0\0getHelpURL\0'
    if settings.count(call) != 1:
        sys.exit('copy_movies: no help button')
    return settings.replace(call, call.replace(b'getHelpURL', b'fwHelpPage'))


def first_tag(movie):
    """Where it starts: after the frame's rectangle, the rate and the number of frames"""
    bits = movie[8] >> 3
    return 8 + (5 + 4 * bits + 7) // 8 + 4


def with_code(movie, code):
    """The movie with a DoAction before its first"""
    position = first_tag(movie)
    while position < len(movie):
        kind, length = divmod(int.from_bytes(movie[position : position + 2], 'little'), 64)
        if kind == DO_ACTION:
            tag = struct.pack('<HI', DO_ACTION * 64 + LONG_TAG, len(code)) + code
            size = struct.pack('<I', len(movie) + len(tag))
            return movie[:4] + size + movie[8:position] + tag + movie[position:]
        position += 2
        if length == LONG_TAG:
            length = int.from_bytes(movie[position : position + 4], 'little')
            position += 4
        position += length
    sys.exit('copy_movies: the movie has no code')


def main():
    program, folder = sys.argv[1:]
    with open(program, 'rb') as file:
        movies = list(movies_in(file.read()))
    settings = movie_with(movies, b'Adobe Flash Player Settings', b'AlertResponse')
    results = {
        'global.swf': movie_with(movies, b'ASnative', b'setInterval', b'createEmptyMovieClip'),
        'settings.swf': with_code(with_help_page(renamed(settings)), settings_code.code() + b'\0'),
    }
    for name, movie in results.items():
        with open(os.path.join(folder, name), 'wb') as file:
            file.write(movie)
        print('%s: %d bytes' % (name, len(movie)))


main()

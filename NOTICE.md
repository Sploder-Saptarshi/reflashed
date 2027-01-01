# Notices

Reflashed's own code and artwork are under the Mozilla Public License 2.0 (`LICENSE`). That licence does not cover what
others made, listed here. The source is at <https://github.com/Sploder-Saptarshi/reflashed>.

Reflashed is not affiliated with, or endorsed by, Adobe or Microsoft. Flash, Flash Player, AIR and Macromedia are
Adobe's trademarks; Windows is Microsoft's.

## Adobe's and Microsoft's

The repository holds no Adobe SDK, Flash Player or bitcode. The build downloads them from where they are published. It
does hold names of symbols, layouts of classes and small patches that refer to Adobe's compiled code.

A built player contains code translated from Adobe AIR 32 and Flash Player 35, two movies that Flash Player carries
inside it, and Windows' "Default Beep" sound. Reflashed's licence grants no right to any of these. Whoever builds or
distributes a player is responsible for having that right.

## In a built player

- **FFmpeg** n7.1.1 (H.264, AAC and MP3 decoding), under the GNU Lesser General Public License 2.1 (`LGPL-2.1.txt`).
  Source: <https://github.com/FFmpeg/FFmpeg/tree/n7.1.1>, with the changes in `native/codecs/ffmpeg.patch`. To use a
  changed FFmpeg, change it and rebuild the player with `native/build/all.sh`.
- **avmplus** (commit 858d034), under the Mozilla Public License 2.0. Source: <https://github.com/adobe/avmplus>.
- **Liberation fonts**, under the SIL Open Font License 1.1 (`fonts-license.txt`; `src/assets/fonts/LICENSE`).
- **7.css**, under the MIT License:

```text
MIT License

Copyright (c) 2021 Khang Nguyen Duy

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Logos and the demo movie

The licence does not cover the Flash, Macromedia and Ruffle logos on the site (`site/img/`), which belong to their
owners, or the demo movie `site/assets/algorithmcrew.swf`, which belongs to its authors.

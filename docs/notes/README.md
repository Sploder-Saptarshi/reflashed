# Notes

What was found out about Flash, AIR and browsers while making Reflashed, and why things are done as they are: Adobe's
rules that are written down nowhere else, measurements, and the traps. [ARCHITECTURE.md](../ARCHITECTURE.md) comes
first; read the file here about the part you change.

|                                                        |                                                                                               |
| ------------------------------------------------------ | --------------------------------------------------------------------------------------------- |
| [engine.md](engine.md)                                 | AIR's bitcode and layouts, the JIT, the garbage collector, Objective-C, memory, damaged files |
| [actionscript-1-2.md](actionscript-1-2.md)             | how ActionScript 1 and 2 come out of Flash Player 35                                          |
| [actionscript.md](actionscript.md)                     | what scripts see: classes, versions, domains, numbers, time limits, Workers                   |
| [page-and-security.md](page-and-security.md)           | addresses, sandboxes, SharedObjects, LocalConnection, requests, sockets, files                |
| [input-and-text.md](input-and-text.md)                 | mouse, keyboard, focus, text fields, fonts                                                    |
| [menus-and-windows.md](menus-and-windows.md)           | the context menu, Settings, About, the start and loading screens                              |
| [video-and-sound.md](video-and-sound.md)               | video, sound, camera and microphone                                                           |
| [graphics.md](graphics.md)                             | the rasteriser, bitmaps, filters, Stage3D, and their speed                                    |
| [browsers-and-extension.md](browsers-and-extension.md) | old browsers, the extension, the userscript, download size                                    |
| [building-and-testing.md](building-and-testing.md)     | the build, the names, Ruffle's tests and Adobe's projector as the judge                       |

Movies are named as the people who reported them called them. They are not in the repository.

**Adding a note**: put it under the subject, not at the end, and correct what it makes wrong. Say what was found and why
the code does what it does; the diff shows the rest.

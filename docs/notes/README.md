# Notes

This is what we found out about Flash, AIR and browsers while making Reflashed: rules of Adobe's that aren't written
down anywhere else, measurements, things we tried and dropped, and traps. If a piece of code looks odd, the reason is
probably here.

Read [ARCHITECTURE.md](../ARCHITECTURE.md) first, then the file about the part you want to change.

| File                                                   | About                                                                                         |
| ------------------------------------------------------ | --------------------------------------------------------------------------------------------- |
| [engine.md](engine.md)                                 | AIR's bitcode and layouts, the JIT, the garbage collector, Objective-C, memory, damaged files |
| [actionscript-1-2.md](actionscript-1-2.md)             | Getting ActionScript 1 and 2 out of Flash Player 35, and its speed                            |
| [actionscript.md](actionscript.md)                     | What scripts see: classes, versions, domains, numbers, time limits, Workers                   |
| [page-and-security.md](page-and-security.md)           | Addresses, sandboxes, SharedObjects, LocalConnection, requests, sockets, files                |
| [input-and-text.md](input-and-text.md)                 | Mouse, keyboard, focus, text fields, fonts                                                    |
| [menus-and-windows.md](menus-and-windows.md)           | The context menu, Settings, About, the start and loading screens                              |
| [video-and-sound.md](video-and-sound.md)               | Video, sound, camera and microphone                                                           |
| [graphics.md](graphics.md)                             | The rasteriser, bitmaps, filters, Stage3D, and their speed                                    |
| [browsers-and-extension.md](browsers-and-extension.md) | Old browsers, the extension, the userscript, the website                                      |
| [building-and-testing.md](building-and-testing.md)     | The build, naming, and how we test                                                            |

Some names come up everywhere:

- A **projector** is Adobe's standalone Flash Player. "Adobe's player" without more detail means the projector of
  version 32, for Windows (under Wine) or Linux.
- **FP35** is Flash Player 35 for the Mac, whose code we can read best because its debug build has symbols.
- **AS2** and **AS3** are ActionScript 2 and 3. AS2 usually includes ActionScript 1, and **AVM1** is the virtual machine
  that runs both.
- The **corpus** is the set of movies in `tests/movies/corpus`.

Movies such as `isle.swf` go by the names people reported them under. They aren't in the repository.

## Adding a note

Put it under the subject it belongs to, and correct whatever it makes wrong. Say what you found and why the code does
what it does. There is no need to retell the change, since the diff shows that.

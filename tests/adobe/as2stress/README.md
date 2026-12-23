Random ActionScript 2 programs. `cNN.as` is the script of the first frame, `cNN.swf` the movie and `cNN.txt` what Adobe's
Flash Player 32 (the Windows debug projector) traces for it.

To build one again, put its script into `base.swf`, an empty SWF 8, with [FFDec](https://github.com/jindrapetrik/jpexs-decompiler):

```bash
mkdir -p /tmp/import/scripts/frame_1
cp c00.as /tmp/import/scripts/frame_1/DoAction.as
java -jar ffdec.jar -importScript base.swf c00.swf /tmp/import
```

# ActionScript 2 stress tests

Small ActionScript 2 programs written to trip up a player. For each one, `cNN.as` is the script of the first frame,
`cNN.swf` is the movie, and `cNN.txt` is what Adobe's Flash Player 32 (the Windows debug projector) traces for it.

After changing a script, put it back into `base.swf`, an empty SWF 8, with
[FFDec](https://github.com/jindrapetrik/jpexs-decompiler):

```bash
mkdir -p /tmp/import/scripts/frame_1
cp c00.as /tmp/import/scripts/frame_1/DoAction.as
java -jar ffdec.jar -importScript base.swf c00.swf /tmp/import
```

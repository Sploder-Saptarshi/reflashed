// CTS_FM_mapFontDesc turns a family and a style into a PostScript name of iOS's fonts. A family it does not
// know keeps its name alone, and the page would not learn that the text is bold or italic: the style is
// appended ("Tahoma,BI", src/player/text/fonts.ts).

typedef struct {
  const unsigned short *name;
  int length;
  int bold;
  int italic;
} FontDesc;

enum { NAME_ROOM = 31 };

typedef struct {
  void *runtime;
  unsigned short name[NAME_ROOM];
} Mapper;

void air_orig_mapFontDesc(FontDesc *mapped, int *error, Mapper *mapper, const FontDesc *asked);

void CTS_FM_mapFontDesc(FontDesc *mapped, int *error, Mapper *mapper, const FontDesc *asked) {
  air_orig_mapFontDesc(mapped, error, mapper, asked);
  const int length = asked->length;
  if (mapped->name != asked->name || !(asked->bold || asked->italic) || length <= 0 ||
      length > NAME_ROOM - 3) {
    return;
  }
  int end = 0;
  for (; end < length; end++) {
    mapper->name[end] = asked->name[end];
  }
  mapper->name[end++] = ',';
  if (asked->bold) {
    mapper->name[end++] = 'B';
  }
  if (asked->italic) {
    mapper->name[end++] = 'I';
  }
  mapped->name = mapper->name;
  mapped->length = end;
}

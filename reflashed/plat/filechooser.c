// File dialogs: FileReference.browse / save / download and FileReferenceList.browse, in AS2 and AS3.
//
// AIR's FileReferenceManager has all of Flash Player's machinery (BrowseInfo and its subclasses, the load and
// save threads, DownloadURLStream), but CTPlayer's dialog hooks were empty on iOS, so browse() returned
// false. These are the hooks, as Flash Player's CommonPlayer has them: Prepare… before the dialog, Display…
// on the file picker's thread, and Parse… when it is closed. That thread waits for the user; here it is
// started once the page has the answer.
//
// The files the user picked are in the VFS as /fileref/<n>/<name>; a file to save is written to such a path
// as well, and the host stores it where the user said when it is closed (src/player/host/files.ts
// host_file_dialog, host_vfs_changed).
#define EXPORT(n) __attribute__((export_name(n)))
typedef unsigned char u8;
typedef unsigned int u32;

typedef struct {
  char *p;
  int n, cap;
} FlashString;

enum { OPEN = 0, SAVE = 1, MULTI = 2 };

// name: a file name to save as, or the filters: a description, a tab, extensions and a newline each
int host_file_dialog(int kind, const char *name, const char *title);

void *malloc(unsigned long);
void free(void *);
unsigned long strlen(const char *);
void *memcpy(void *, const void *, unsigned long);
void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(unsigned long n, int opts);
int _ZNK10CorePlayer21CalcCorePlayerVersionEv(const void *cp);
void _ZN10ScriptAtom8NewArrayEP10CorePlayer(int *atom, void *cp);
void _ZN10ScriptAtom9SetStringEP10CorePlayerPKci(int *atom, void *cp, const char *s, int version);
void _ZN12ScriptObject4PushERK10ScriptAtomt(void *o, const int *atom, unsigned short flags);
void *_ZN20EnterSecurityContextC1EP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEE(void *e, void *cp,
                                                                                      void *ctx);
void *_ZN20EnterSecurityContextD1Ev(void *e);
void *_ZN15FlashFileStringC1Ev(void *s);
void *_ZN15FlashFileStringC1E6E_UTF8PKc(void *s, int utf8, const char *path);
extern void *_ZTV16SaveDialogResult[];

// the one that is open (a FileReferenceManager has one at a time)
static struct {
  void *thread;
  void (*start)(void *);
  void *arg;
} dialog;

// picked: the paths, each followed by a newline; null: cancelled
static int kind;
static char *name, *title, *picked;

static char *copy(const char *s, int n) {
  char *r = malloc(n + 1);
  memcpy(r, s, n);
  r[n] = 0;
  return r;
}

static void prepare(int k, char *n, const FlashString *t) {
  if (dialog.thread) {
    free(n);
    return;
  }
  free(name);
  free(title);
  free(picked);
  picked = 0;
  kind = k;
  name = n;
  title = t && t->n ? copy(t->p, t->n) : 0;
}

_Bool _ZN8CTPlayer26GetUseFilePickerThreadImplEv(void *cp) {
  return 1;
}

// filters: ParseBrowseFilterList's new FlashString[3 * count] of description, extensions ("*.jpg;*.png") and
// Mac types
_Bool _ZN8CTPlayer25PrepareForFileChooserImplE15FileChooserTypebN4MMgc5GCAPI5GCRefI15SecurityContextEEP11FlashStringS7_S7_(
    void *cp, int type, _Bool multi, void *ctx, const FlashString *filters, const FlashString *t,
    const FlashString *t2) {
  int count = filters ? ((const int *)filters)[-1] : 0, n = 0;
  for (int i = 0; i + 2 < count; i += 3) {
    n += filters[i].n + filters[i + 1].n + 2;
  }
  char *s = malloc(n + 1);
  int k = 0;
  for (int i = 0; i + 2 < count; i += 3) {
    for (int j = 0; j < 2; j++) {
      memcpy(s + k, filters[i + j].p, filters[i + j].n);
      k += filters[i + j].n;
      s[k++] = j ? '\n' : '\t';
    }
  }
  s[k] = 0;
  prepare(multi ? MULTI : OPEN, s, t);
  return 1;
}

_Bool _ZN8CTPlayer28PrepareForFileSaveDialogImplEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKcP11FlashStringS8_(
    void *cp, void *ctx, const char *file, const FlashString *t, const FlashString *t2) {
  prepare(SAVE, copy(file ? file : "", file ? (int)strlen(file) : 0), t);
  return 1;
}

// TSafeThread::Start with BrowseInfo::RunShowFilePickerThread (threads.c)
void air_file_dialog_start(void *thread, void (*start)(void *), void *arg) {
  dialog.thread = thread;
  dialog.start = start;
  dialog.arg = arg;
  host_file_dialog(kind, name ? name : "", title ? title : "");
}

// the movie went, or cancel()
void air_file_dialog_stop(void *thread) {
  if (dialog.thread == thread) {
    dialog.thread = 0;
  }
}

// the save thread is started with the dialog and waits on a mutex for its outcome: is that still to come
// (threads.c)?
_Bool air_file_dialog_pending(void) {
  return dialog.thread || (kind == SAVE && picked);
}

// from the page, when the dialog is closed: the paths (malloc'ed), or null when the user cancelled it
EXPORT("air_file_dialog_done") void air_file_dialog_done(char *paths) {
  if (!dialog.thread) {
    free(paths);
    return;
  }
  free(picked);
  picked = paths;
  dialog.thread = 0;
  dialog.start(dialog.arg);  // BrowseInfo::DisplayFileChooser, which asks one of these two
}

_Bool _ZN8CTPlayer22DisplayFileChooserImplEv(void *cp) {
  return picked != 0;
}

_Bool _ZN8CTPlayer25DisplayFileSaveDialogImplEv(void *cp) {
  return picked != 0;
}

void _ZN8CTPlayer26ParseFileChooserResultImplE15FileChooserTypeR10ScriptAtomN4MMgc5GCAPI5GCRefI15SecurityContextEEb(
    void *cp, int type, int *out, void *ctx, _Bool multi) {
  if (!picked) {
    return;
  }
  int e[4];  // the array is the movie's, as in Flash Player
  if (ctx) {
    _ZN20EnterSecurityContextC1EP10CorePlayerN4MMgc5GCAPI5GCRefI15SecurityContextEE(e, cp, ctx);
  }
  _ZN10ScriptAtom8NewArrayEP10CorePlayer(out, cp);
  if (ctx) {
    _ZN20EnterSecurityContextD1Ev(e);
  }
  for (char *p = picked, *e; *p; p = e + 1) {
    for (e = p; *e != '\n'; e++)
      ;
    *e = 0;
    int a = 2;
    _ZN10ScriptAtom9SetStringEP10CorePlayerPKci(&a, cp, p, _ZNK10CorePlayer21CalcCorePlayerVersionEv(cp));
    _ZN12ScriptObject4PushERK10ScriptAtomt((void *)(*out & -8), &a, 0);
    *e = '\n';
  }
}

// SaveDialogResult {vtable, the path, the temporary file's path, an error}
void *_ZN8CTPlayer29ParseFileSaveDialogResultImplEv(void *cp) {
  if (!picked) {
    return 0;
  }
  char *p = copy(picked, (int)strlen(picked) - 1);
  char *r = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(40, 1);
  *(void **)r = _ZTV16SaveDialogResult + 2;
  _ZN15FlashFileStringC1E6E_UTF8PKc(r + 4, 0, p);
  _ZN15FlashFileStringC1Ev(r + 20);
  *(int *)(r + 36) = 0;
  free(p);
  return r;
}

// iOS had no downloads and said so in an alert; the class it derives from does them
int _ZN20FileReferenceManager8DownloadEP13FileReferencePKcP10CorePlayerRK11FlashString(void *m, void *file,
                                                                                       const char *url,
                                                                                       void *cp,
                                                                                       const void *def);

int _ZN28PlatformFileReferenceManager8DownloadEP13FileReferencePKcP10CorePlayerRK11FlashString(
    void *m, void *file, const char *url, void *cp, const void *def) {
  return _ZN20FileReferenceManager8DownloadEP13FileReferencePKcP10CorePlayerRK11FlashString(m, file, url, cp,
                                                                                            def);
}

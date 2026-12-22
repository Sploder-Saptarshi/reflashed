# airstubs.py: AS3 classes that AIR for iOS ships as stubs (or that answer as an app) get bodies that do what Flash
# Player's do. lcabc.py calls patch() on its copy of avmglue's ABC, after airapi.py. Bodies only name multinames that the
# old bodies or the classes' own traits use, plus new private slots; no method is added.
import struct
import abcedit

HEAD = 'getlocal0; pushscope; '

def patch(raw):
    a = abcedit.Abc(raw)
    assert a.bytes() == raw[:a.end], 'abcedit: not the same bytes when written back'
    CM, CMI = a.cls('flash.ui.ContextMenu'), a.cls('flash.ui.ContextMenuItem')
    BII, CLI = a.cls('flash.ui.ContextMenuBuiltInItems'), a.cls('flash.ui.ContextMenuClipboardItems')
    IO, NMI = a.cls('flash.display.InteractiveObject'), a.cls('flash.display.NativeMenuItem')
    def names(c, static=False): return {a.local(t.name): t.name for t in (c.ctraits if static else c.traits)}
    def used(m):   # the multinames a body names, by local name
        out = {}; r = abcedit.R(a.body_of[m].code)
        while r.p < len(r.b):
            kinds = abcedit.OPS[r.u8()][1]
            for k in kinds:
                if k == '3': r.raw(3)
                elif k == 'b': r.u8()
                elif k == 'L': r.raw(3); [r.raw(3) for _ in range(r.u30() + 1)]
                elif k == 'D': r.u8(); r.u30(); r.u8(); r.u30()
                else:
                    v = r.u30()
                    if k == 'm': out[a.local(v)] = v
        return out
    def get(c, n, src, nm, static=False, **k): a.set_body(a.trait(c, n, 'getter', static).b, HEAD + src, nm, **k)
    def put(c, n, src, nm, static=False, **k): a.set_body(a.trait(c, n, 'setter', static).b, HEAD + src, nm, **k)
    def meth(c, n, src, nm, static=False, **k): a.set_body(a.trait(c, n, 'method', static).b, HEAD + src, nm, **k)
    def slot(c, name, typ):   # a new private slot
        mn = a.private(c, name); c.traits.append(abcedit.Trait(mn, 0, 0, typ)); return mn
    def kept(c, name, typ=None):   # a stub property that keeps what it is given
        g, s = a.trait(c, name, 'getter'), a.trait(c, name, 'setter'); mn = slot(c, '_' + name, typ or a.methods[g.b].ret)
        get(c, name, 'getlocal0; getproperty @s; returnvalue', {'s': mn}); put(c, name, 'getlocal0; getlocal1; setproperty @s; returnvoid', {'s': mn}); return mn

    # ---- the context menu
    bn = {n: v for n, v in names(BII).items() if n != 'clone'}; assert len(bn) == 8, bn
    a.set_body(BII.iinit, HEAD + 'getlocal0; constructsuper 0; ' + ''.join('getlocal0; pushtrue; setproperty @%s; ' % n for n in bn) + 'returnvoid', bn)
    cn = {n: kept(CLI, n) for n in ('cut', 'copy', 'paste', 'clear', 'selectAll')}
    a.set_body(CLI.iinit, HEAD + 'getlocal0; constructsuper 0; getlocal0; pushtrue; setproperty @selectAll; returnvoid', cn)
    meth(CLI, 'clone', 'findpropstrict @C; constructprop @C 0; coerce @C; setlocal1; ' + ''.join('getlocal1; getlocal0; getproperty @%s; setproperty @%s; ' % (n, n) for n in cn)
         + 'getlocal1; returnvalue', dict(cn, C=CLI.name), local=2)
    n = names(CM); n.update(B=BII.name, L=CLI.name, M=CM.name, I=CMI.name)
    a.set_body(CM.iinit, HEAD + 'getlocal0; constructsuper 0; getlocal0; newarray 0; setproperty @customItems; '
               'getlocal0; findpropstrict @B; constructprop @B 0; setproperty @builtInItems; '
               'getlocal0; findpropstrict @L; constructprop @L 0; setproperty @clipboardItems; returnvoid', n)
    # clone(): the items are cloned one by one
    n['bclone'] = a.trait(BII, 'clone', 'method').name; n['lclone'] = a.trait(CLI, 'clone', 'method').name; n['iclone'] = a.trait(CMI, 'clone', 'method').name
    n['length'] = n['push'] = n['idx'] = 0
    find = lambda s: next(i for i, m in enumerate(a.mns) if m and m[0] in (7, 9) and a.local(i) == s and (m[0] == 9 or a.uri(m[1])[1] in ('', 'http://adobe.com/AS3/2006/builtin')))
    n['length'] = find('length'); n['push'] = find('push'); n['idx'] = next(i for i, m in enumerate(a.mns) if m and m[0] == 27)
    n0 = n
    meth(CM, 'clone', '''findpropstrict @M; constructprop @M 0; coerce @M; setlocal1
        getlocal1; getlocal0; getproperty @builtInItems; callproperty @bclone 0; setproperty @builtInItems
        getlocal1; getlocal0; getproperty @clipboardItems; callproperty @lclone 0; setproperty @clipboardItems
        getlocal1; getlocal0; getproperty @clipboardMenu; setproperty @clipboardMenu
        getlocal1; getlocal0; getproperty @link; setproperty @link
        pushbyte 0; setlocal2; jump T
        L: label; getlocal1; getproperty @customItems; getlocal0; getproperty @customItems; getlocal2; getproperty @idx; callproperty @iclone 0; callproperty @push 1; pop
        getlocal2; increment_i; setlocal2
        T: getlocal2; getlocal0; getproperty @customItems; getproperty @length; iflt L
        getlocal1; returnvalue''', n, stack=6, local=3)
    ni = names(CMI); ni.update(I=CMI.name, enabled=a.trait(NMI, 'enabled', 'getter').name)
    meth(CMI, 'clone', 'findpropstrict @I; ' + ''.join('getlocal0; getproperty @%s; ' % x for x in ('caption', 'separatorBefore', 'enabled', 'visible')) + 'constructprop @I 4; returnvalue', ni, stack=5)
    # InteractiveObject.contextMenu: null until set. AIR gives a text field a menu when asked for one; here only the
    # handler of the right click does, so that the text field's own menu still opens
    g = a.trait(IO, 'contextMenu', 'getter').b; h = a.trait(IO, 'onContextMenuEvent', 'method').b
    u = dict(used(h)); u['CM'] = CM.name; u['m'] = used(g)['m_contextMenu']
    get(IO, 'contextMenu', 'getlocal0; getproperty @m; returnvalue', u)
    for c in a.classes:   # (Stage overrides it)
        for t in c.traits:
            if a.local(t.name) == 'contextMenu' and t.kind == 2: a.methods[t.b].ret = CM.name
            if a.local(t.name) == 'contextMenu' and t.kind == 3: a.methods[t.b].params = [CM.name]
    for t in IO.traits:
        if a.local(t.name) == 'm_contextMenu': t.b = CM.name
    a.set_body(h, HEAD + '''getlocal1; callproperty @isDefaultPrevented 0; iftrue E
        getlocal0; getproperty @m; coerce @CM; setlocal2
        getlocal2; pushnull; ifne H
        getlocal0; callproperty @_isRichTextEditor 0; iffalse E
        findpropstrict @CM; constructprop @CM 0; coerce @CM; setlocal2
        H: getlocal0; callproperty @_setContextMenuOwner 0; pop
        getlocal2; getlocal1; callproperty @dispatchContextMenuSelect 1; pop
        getlocal2; findpropstrict @stage; getproperty @stage; getlocal1; getproperty @stageX; getlocal1; getproperty @stageY; callproperty @display 3; pop
        getlocal1; callproperty @stopPropagation 0; pop
        E: returnvoid''', u)

    # ---- input method editor: there on every desktop, though none is active (setting its mode then throws)
    IME, PJ = a.cls('flash.system.IME'), a.cls('flash.printing.PrintJob')
    get(IME, 'isSupported', 'pushtrue; returnvalue', {}, True)
    err = used(a.trait(PJ, 'start', 'method').b)
    put(IME, 'conversionMode', 'findpropstrict @Error; getproperty @Error; findpropstrict @Error; getproperty @Error; pushshort 2063; callproperty @throwError 2; pop; returnvoid', err, True)
    get(IME, 'conversionMode', "pushstring 'UNKNOWN'; returnvalue", {}, True)

    # ---- printing: start() answers as when the visitor closes the print dialog
    n = names(PJ)
    get(PJ, 'isSupported', 'pushtrue; returnvalue', {}, True)
    get(PJ, 'orientation', "pushstring '0'; returnvalue", {})
    for x in ('start', 'start2'): meth(PJ, x, 'pushfalse; returnvalue', {})
    meth(PJ, 'send', 'returnvoid', {})
    e2 = dict(err); e2.update(used(a.trait(PJ, 'addPage', 'method').b))   # an Error, not an IOError
    meth(PJ, 'addPage', 'findpropstrict @Error; getproperty @Error; findpropstrict @Error; getproperty @Error; pushshort 2057; callproperty @throwError 2; pop; returnvoid', e2)

    # ---- sound devices
    AD, MIC = a.cls('flash.media.AudioDeviceManager'), a.cls('flash.media.Microphone')
    ins = a.private(AD, 'manager'); AD.ctraits.append(abcedit.Trait(ins, 0, 0, AD.name)); n = {'i': ins, 'A': AD.name, 'g': a.trait(AD, 'getInstance', 'method', True).name}
    get(AD, 'isSupported', 'pushtrue; returnvalue', {}, True)
    get(AD, 'audioDeviceManager', '''findpropstrict @i; getproperty @i; iftrue H; findpropstrict @i; findpropstrict @g; callproperty @g 0; coerce @A; setproperty @i
        H: findpropstrict @i; getproperty @i; returnvalue''', n, True, stack=3)
    get(AD, 'deviceNames', 'newarray 0; returnvalue', {}); get(AD, 'selectedDeviceIndex', 'pushbyte 0; returnvalue', {}); put(AD, 'selectedDeviceIndex', 'returnvoid', {})
    get(MIC, 'names', 'newarray 0; returnvalue', {}, True)

    # ---- toString() of the events: AIR prints fields that Flash Player's events don't have (or don't print), and
    # Flash Player asks the two gesture events for a field "args" that is not there
    def args(cls, drop, args=False):
        m = a.trait(a.cls('flash.events.' + cls), 'toString', 'method').b; o = a.ops(m)
        c = [i for i, x in enumerate(o) if x[1] == 'callproperty' and x[2].startswith('formatToString')]; assert len(c) == 1, cls
        c = c[0]; n = int(o[c][2].split()[-1]); have = [x[2].strip("'") for x in o[c - n:c]]
        assert all(d in have for d in drop) and all(x[1] == 'pushstring' for x in o[c - n:c]), (cls, have)
        keep = [x for x in have if x not in drop]
        if args: keep.insert(keep.index('phase') + 1, 'args')
        a.splice(m, o[c - n][0], o[c + 1][0], ''.join("pushstring '%s'; " % x for x in keep) + 'callproperty @f %d' % len(keep), {'f': used(m)['formatToString']})
    for x in ('ErrorEvent', 'AsyncErrorEvent', 'IOErrorEvent', 'SecurityErrorEvent'): args(x, ['errorID'])
    keys = ['commandKey', 'controlKey']
    args('FocusEvent', ['direction']); args('KeyboardEvent', keys); args('MouseEvent', keys + ['clickCount']); args('GestureEvent', keys)
    args('PressAndTapGestureEvent', keys, True); args('TransformGestureEvent', keys + ['velocity'], True)
    args('TouchEvent', keys + ['timestamp', 'touchIntent', 'isTouchPointCanceled'])

    # ---- the clipboard of a web movie takes text, HTML and rich text; files, bitmaps and links are the application's
    CB = a.cls('flash.desktop.Clipboard')
    def formats():
        return next(i for i, m in enumerate(a.mns) if m and m[0] == 7 and a.local(i) == 'URL_FORMAT'), next(i for i, m in enumerate(a.mns) if m and m[0] == 7 and a.local(i) == 'BITMAP_FORMAT')
    for name in ('setData', 'setDataHandler'):
        m = a.trait(CB, name, 'method').b; o = a.ops(m); u = used(m)
        i = next(i for i, x in enumerate(o) if x[1] == 'getproperty' and x[2] == 'FILE_PROMISE_LIST_FORMAT')
        j = next(j for j in range(i, len(o)) if o[j][1] == 'pushfalse'); s = i - (3 if name == 'setData' else 4)
        # [the format; ClipboardFormats.FILE_PROMISE_LIST_FORMAT; ... iffalse] pushfalse; returnvalue
        val = 'getlocal1' if name == 'setData' else 'getscopeobject 1; getslot 1'
        want = [val.split(';')[0].split()[0]] + (['getslot'] if name != 'setData' else []) + ['findpropstrict', 'getproperty', 'getproperty', 'equals']
        assert [x[1] for x in o[s:i + 2]] == want, (name, o[s:i + 2])
        alls = dict(u, URL_FORMAT=formats()[0], BITMAP_FORMAT=formats()[1], FILE_LIST_FORMAT=next(i for i, m_ in enumerate(a.mns) if m_ and m_[0] == 7 and a.local(i) == 'FILE_LIST_FORMAT'))
        a.splice(m, o[s][0], o[j][0], ' '.join('%s; findpropstrict @ClipboardFormats; getproperty @ClipboardFormats; getproperty @%s; ifeq F;' % (val, f)
                 for f in ('URL_FORMAT', 'FILE_LIST_FORMAT', 'BITMAP_FORMAT', 'FILE_PROMISE_LIST_FORMAT')) + ' jump N; F: pushfalse; returnvalue; N: nop', alls)
        o = a.ops(m); k = next(k for k, x in enumerate(o) if x[1] == 'nop' and o[k - 1][1] == 'returnvalue'); assert [x[1] for x in o[k + 1:k + 3]] == ['pushfalse', 'returnvalue']
        a.splice(m, o[k + 1][0], o[k + 3][0], '', {})   # the old answer
    m = a.trait(CB, 'initFormatMap', 'method', True).b; o = a.ops(m)
    c = [i for i, x in enumerate(o) if x[1] == 'callproperty' and 'addFormatMapping' in x[2]]; assert len(c) == 7
    assert [x[2] for x in o if x[2].endswith('_FORMAT')] == ['TEXT_FORMAT', 'HTML_FORMAT', 'RICH_TEXT_FORMAT', 'URL_FORMAT', 'BITMAP_FORMAT', 'FILE_LIST_FORMAT', 'FILE_PROMISE_LIST_FORMAT']
    a.splice(m, o[c[2] + 2][0], o[c[6] + 2][0], '', {})

    # What the movie put there: AIR for iOS keeps text only. Here everything but text (which goes to the page's clipboard,
    # airwasm/plat/desktop.c) stays in the object: the native names in order, their values and their handlers. putURL and
    # getURL, which a web movie can't reach any more, do the natives' security checks (a user's action; a paste).
    u = dict(names(CB)); u.update(used(a.trait(CB, 'convertFlashFormat', 'method').b)); u.update(used(a.trait(CB, 'hasFormat', 'method').b)); u.update(used(a.trait(CB, 'setData', 'method').b))
    AR, OB = next(i for i, x in enumerate(a.mns) if x and x[0] == 7 and a.local(i) == 'Array'), next(i for i, x in enumerate(a.mns) if x and x[0] == 7 and a.local(i) == 'Object')
    u.update(n=slot(CB, 'names', AR), v=slot(CB, 'values', OB), h=slot(CB, 'handlers', OB), A=AR, O=OB, F=used(a.trait(CB, 'convertNativeFormat', 'method').b)['Function'],
             idx=n0['idx'], push=n0['push'], length=n0['length'], splice=find('splice'), indexOf=u['indexOf'], substr=used(a.trait(CB, 'convertNativeFormat', 'method').b)['substr'],
             B=used(a.trait(CB, 'putSerialization', 'method').b)['ByteArray'], writeBytes=find('writeBytes'), position=find('position'))
    lab = iter(range(1000))
    EMPTY = 'getlocal0; newarray 0; setproperty @n; getlocal0; newobject 0; setproperty @v; getlocal0; newobject 0; setproperty @h; '
    def prefix(x): return 'findpropstrict @ClipboardFormats; getproperty @ClipboardFormats; getproperty @%s; ' % x
    def add(f): l = 'A%d' % next(lab); return 'getlocal0; getproperty @n; %s; callproperty @indexOf 1; pushbyte 0; ifge %s; getlocal0; getproperty @n; %s; callproperty @push 1; pop; %s: ' % (f, l, f, l)
    def store(f, val, into='v', other='h'): return add(f) + 'getlocal0; getproperty @%s; %s; %s; setproperty @idx; getlocal0; getproperty @%s; %s; deleteproperty @idx; pop; ' % (into, f, val, other, f)
    def fetch(f, r):   # local r: the value of format f, after its handler (called once)
        l = 'H%d' % next(lab)
        return ('getlocal0; callproperty @getURL 0; pop; getlocal0; getproperty @h; %s; getproperty @idx; coerce @F; setlocal %d; getlocal %d; iffalse %s; '
                'getlocal0; getproperty @h; %s; deleteproperty @idx; pop; getlocal %d; pushnull; call 0; pop; %s: getlocal0; getproperty @v; %s; getproperty @idx; setlocal %d; ' % (f, r, r, l, f, r, l, f, r))
    def copy(l, r): return 'findpropstrict @B; constructprop @B 0; coerce @B; setlocal %d; getlocal %d; getlocal %d; callproperty @writeBytes 1; pop; getlocal %d; pushbyte 0; setproperty @position; ' % (r, r, l, r)
    WR = "getlocal0; pushstring ''; callproperty @putURL 1; pop; "   # may the movie write now?
    a.splice(CB.iinit, a.ops(CB.iinit)[-1][0], a.ops(CB.iinit)[-1][0] + 1, EMPTY + 'returnvoid', u); a.body_of[CB.iinit].stack = 4
    meth(CB, 'clear', "getlocal0; pushstring ''; callproperty @putString 1; pop; " + EMPTY + 'returnvoid', u)
    def forget(f): l = 'C%d' % next(lab); return ('getlocal0; getproperty @n; %s; callproperty @indexOf 1; convert_i; setlocal2; getlocal2; pushbyte 0; iflt %s; getlocal0; getproperty @n; getlocal2; pushbyte 1; callproperty @splice 2; pop; '
        'getlocal0; getproperty @v; %s; deleteproperty @idx; pop; getlocal0; getproperty @h; %s; deleteproperty @idx; pop; %s: ' % (f, l, f, f, l))
    meth(CB, 'clearData', "getlocal1; pushnull; ifstrictne K; findpropstrict @Error; getproperty @Error; findpropstrict @TypeError; getproperty @TypeError; pushshort 2007; pushstring 'format'; callproperty @throwError 3; pop; K: " + WR + "getlocal1; pushstring 'air:text'; ifne T; getlocal0; pushstring ''; callproperty @putString 1; pop; T: " + forget('getlocal1')
         + forget(prefix('REFERENCE_PREFIX') + 'getlocal1; add') + forget(prefix('SERIALIZATION_PREFIX') + 'getlocal1; add') + 'returnvoid', u, stack=5, local=3)
    # locals: 1 the answer, 2 an index, 3 a name
    strip = lambda x: 'getlocal3; ' + prefix(x) + 'callproperty @indexOf 1; pushbyte 0; ifne %s; getlocal3; ' % x + prefix(x) + 'getproperty @length; callproperty @substr 1; coerce_s; setlocal3; %s: ' % x
    get(CB, 'formats', "newarray 0; coerce @A; setlocal1; getlocal0; getproperty @supportsFilePromise; iftrue P; " + forget("pushstring 'air:text'") + 'jump S; P: ' + add("pushstring 'air:text'")
        + 'S: pushbyte 0; setlocal2; jump T; L: label; getlocal0; getproperty @n; getlocal2; getproperty @idx; coerce_s; setlocal3; ' + strip('REFERENCE_PREFIX') + strip('SERIALIZATION_PREFIX')
        + 'getlocal1; getlocal3; callproperty @indexOf 1; pushbyte 0; ifge D; getlocal1; getlocal3; callproperty @push 1; pop; D: getlocal2; increment_i; setlocal2; '
        'T: getlocal2; getlocal0; getproperty @n; getproperty @length; iflt L; getlocal1; returnvalue', u, stack=5, local=4)
    m = a.trait(CB, 'convertFlashFormat', 'method').b; p0 = next(p for p, o, x in a.ops(m) if o == 'pushtrue')   # setting text fixes its place among the names
    a.splice(m, p0, p0, 'getlocal0; getproperty @formats; pop; ', u)
    # a handler for text runs at once: a page can't fill the system's clipboard later
    meth(CB, 'nativeSetHandler', WR + "getlocal1; pushstring 'air:text'; ifne N; getlocal2; pushnull; call 0; pop; returnvoid; N: " + store('getlocal1', 'getlocal2', 'h', 'v') + 'returnvoid', u, stack=5)
    meth(CB, 'putObjectReference', WR + store('getlocal1', 'getlocal2') + 'returnvoid', u, stack=5)
    meth(CB, 'getObjectReference', fetch('getlocal1', 2) + 'getlocal2; returnvalue', u, stack=5, local=3)
    meth(CB, 'putHTML', WR + store("pushstring 'air:html'", 'getlocal1') + 'returnvoid', u, stack=5)
    meth(CB, 'getHTML', fetch("pushstring 'air:html'", 1) + 'getlocal1; coerce_s; returnvalue', u, stack=5, local=2)
    meth(CB, 'putRTF', WR + copy(1, 2) + store("pushstring 'air:rtf'", 'getlocal2') + 'returnvoid', u, stack=5, local=3)
    meth(CB, 'getRTF', fetch("pushstring 'air:rtf'", 1) + 'getlocal1; iffalse N; ' + copy(1, 2) + 'getlocal2; returnvalue; N: pushnull; returnvalue', u, stack=5, local=3)
    meth(CB, 'putByteArray', WR + copy(2, 3) + store('getlocal1', 'getlocal3') + 'returnvoid', u, stack=5, local=4)
    meth(CB, 'getByteArray', fetch('getlocal1', 2) + 'getlocal2; iffalse N; ' + copy(2, 3) + 'getlocal3; returnvalue; N: pushnull; returnvalue', u, stack=5, local=4)

    # ---- a User-Agent header stays among the request's headers (AIR moves it to URLRequest.userAgent)
    a.set_body(a.trait(a.cls('flash.net.URLRequest'), 'filterRequestHeaders', 'method').b, HEAD + 'pushtrue; returnvalue', {})

    # ---- files and events
    get(a.cls('flash.net.FileReference'), 'creator', 'pushnull; returnvalue', {})
    TG = a.cls('flash.events.TransformGestureEvent'); m = a.methods[TG.iinit]
    m.opts[-1] = (a.add(a.doubles, struct.pack('<d', float('nan'))), 6)   # velocity
    return a.bytes()

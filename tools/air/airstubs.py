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

    # ---- sound devices
    AD, MIC = a.cls('flash.media.AudioDeviceManager'), a.cls('flash.media.Microphone')
    ins = a.private(AD, 'manager'); AD.ctraits.append(abcedit.Trait(ins, 0, 0, AD.name)); n = {'i': ins, 'A': AD.name, 'g': a.trait(AD, 'getInstance', 'method', True).name}
    get(AD, 'isSupported', 'pushtrue; returnvalue', {}, True)
    get(AD, 'audioDeviceManager', '''findpropstrict @i; getproperty @i; iftrue H; findpropstrict @i; findpropstrict @g; callproperty @g 0; coerce @A; setproperty @i
        H: findpropstrict @i; getproperty @i; returnvalue''', n, True, stack=3)
    get(AD, 'deviceNames', 'newarray 0; returnvalue', {}); get(AD, 'selectedDeviceIndex', 'pushbyte 0; returnvalue', {}); put(AD, 'selectedDeviceIndex', 'returnvoid', {})
    get(MIC, 'names', 'newarray 0; returnvalue', {}, True)

    # ---- files and events
    get(a.cls('flash.net.FileReference'), 'creator', 'pushnull; returnvalue', {})
    TG = a.cls('flash.events.TransformGestureEvent'); m = a.methods[TG.iinit]
    m.opts[-1] = (a.add(a.doubles, struct.pack('<d', float('nan'))), 6)   # velocity
    return a.bytes()

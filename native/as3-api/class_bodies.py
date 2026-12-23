"""Gives ActionScript classes that AIR for iOS ships as stubs, or that answer as an app, the bodies that make them do
what Flash Player's do. patch_avmglue.py calls patch() after flash_api.py.

Bodies are written in byte code assembly (Abc.assemble). They only name multinames that the old bodies or the classes'
own members use, plus new private slots; no method is added.
"""

import itertools
import struct

from abc_file import MULTINAME, MULTINAME_LATE, QNAME, Trait

ENTER = 'getlocal0; pushscope; '
AS3_NAMESPACES = ('', 'http://adobe.com/AS3/2006/builtin')


class ClassPatch:
    """A class whose members get new bodies"""

    def __init__(self, abc, name):
        self.abc = abc
        self.cls = abc.cls(name)
        self.name = self.cls.name

    def names(self):
        """The multinames of the instance members, by local name"""
        return {self.abc.local(trait.name): trait.name for trait in self.cls.traits}

    def name_of(self, member, kind='method', static=False):
        return self.abc.trait(self.cls, member, kind, static).name

    def index(self, member, kind='method', static=False):
        return self.abc.method(self.cls, member, kind, static)

    def names_used(self, member, kind='method', static=False):
        return self.abc.names_used(self.index(member, kind, static))

    def constructor(self, source, names):
        self.abc.set_body(self.cls.constructor, ENTER + source, names)

    def method(self, member, source, names=None, static=False, **sizes):
        self.abc.set_body(self.index(member, 'method', static), ENTER + source, names or {}, **sizes)

    def getter(self, member, source, names=None, static=False, **sizes):
        self.abc.set_body(self.index(member, 'getter', static), ENTER + source, names or {}, **sizes)

    def setter(self, member, source, names=None, static=False, **sizes):
        self.abc.set_body(self.index(member, 'setter', static), ENTER + source, names or {}, **sizes)

    def slot(self, name, type_name, static=False):
        """A new private variable"""
        multiname = self.abc.private_name(self.cls, name)
        self.cls.members(static).append(Trait(multiname, 'slot', 0, type_name))
        return multiname

    def keep_value(self, member):
        """Makes a stub property keep what it is given"""
        value_type = self.abc.methods[self.index(member, 'getter')].returns
        slot = {'slot': self.slot('_' + member, value_type)}
        self.getter(member, 'getlocal0; getproperty @slot; returnvalue', slot)
        self.setter(member, 'getlocal0; getlocal1; setproperty @slot; returnvoid', slot)
        return slot['slot']


def qname(abc, name):
    """The first qualified name in the file's pool with this local name"""
    return next(
        i for i, value in enumerate(abc.multinames) if value and value[0] == QNAME and abc.local(i) == name
    )


def as3_name(abc, name):
    """A public or AS3 name, such as length or push"""

    def matches(index, value):
        if not value or abc.local(index) != name:
            return False
        return value[0] == MULTINAME or (value[0] == QNAME and abc.uri(value[1]) in AS3_NAMESPACES)

    return next(
        i
        for i, value in enumerate(abc.multinames)
        if value and value[0] in (QNAME, MULTINAME) and matches(i, value)
    )


def index_name(abc):
    """The name of an access by index, a[i]"""
    return next(i for i, value in enumerate(abc.multinames) if value and value[0] == MULTINAME_LATE)


def throw_error(error_class, code, *arguments):
    """Error.throwError(error_class, code, arguments...)"""
    source = f'findpropstrict @Error; getproperty @Error; findpropstrict @{error_class}; getproperty @{error_class}; '
    source += f'pushshort {code}; ' + ''.join(f"pushstring '{argument}'; " for argument in arguments)
    return source + f'callproperty @throwError {2 + len(arguments)}; pop; '


# ---- the context menu


def patch_context_menu(abc):
    menu = ClassPatch(abc, 'flash.ui.ContextMenu')
    item = ClassPatch(abc, 'flash.ui.ContextMenuItem')
    built_in = ClassPatch(abc, 'flash.ui.ContextMenuBuiltInItems')
    clipboard = ClassPatch(abc, 'flash.ui.ContextMenuClipboardItems')

    flags = {name: multiname for name, multiname in built_in.names().items() if name != 'clone'}
    assert len(flags) == 8, flags
    set_flags = ''.join(f'getlocal0; pushtrue; setproperty @{name}; ' for name in flags)
    built_in.constructor(f'getlocal0; constructsuper 0; {set_flags} returnvoid', flags)

    names = {name: clipboard.keep_value(name) for name in ('cut', 'copy', 'paste', 'clear', 'selectAll')}
    clipboard.constructor(
        'getlocal0; constructsuper 0; getlocal0; pushtrue; setproperty @selectAll; returnvoid', names
    )
    copy_flags = ''.join(
        f'getlocal1; getlocal0; getproperty @{name}; setproperty @{name}; ' for name in names
    )
    clipboard.method(
        'clone',
        f'findpropstrict @Items; constructprop @Items 0; coerce @Items; setlocal1; {copy_flags} getlocal1; returnvalue',
        {**names, 'Items': clipboard.name},
        local=2,
    )

    names = {
        **menu.names(),
        'ContextMenu': menu.name,
        'BuiltInItems': built_in.name,
        'ClipboardItems': clipboard.name,
        'cloneBuiltIn': built_in.name_of('clone'),
        'cloneClipboard': clipboard.name_of('clone'),
        'cloneItem': item.name_of('clone'),
        'length': as3_name(abc, 'length'),
        'push': as3_name(abc, 'push'),
        'index': index_name(abc),
    }
    menu.constructor(
        """getlocal0; constructsuper 0
        getlocal0; newarray 0; setproperty @customItems
        getlocal0; findpropstrict @BuiltInItems; constructprop @BuiltInItems 0; setproperty @builtInItems
        getlocal0; findpropstrict @ClipboardItems; constructprop @ClipboardItems 0; setproperty @clipboardItems
        returnvoid""",
        names,
    )
    menu.method(
        'clone',
        """findpropstrict @ContextMenu; constructprop @ContextMenu 0; coerce @ContextMenu; setlocal1
        getlocal1; getlocal0; getproperty @builtInItems; callproperty @cloneBuiltIn 0; setproperty @builtInItems
        getlocal1; getlocal0; getproperty @clipboardItems; callproperty @cloneClipboard 0; setproperty @clipboardItems
        getlocal1; getlocal0; getproperty @clipboardMenu; setproperty @clipboardMenu
        getlocal1; getlocal0; getproperty @link; setproperty @link
        pushbyte 0; setlocal2; jump Test
        Loop: label
        getlocal1; getproperty @customItems
        getlocal0; getproperty @customItems; getlocal2; getproperty @index; callproperty @cloneItem 0
        callproperty @push 1; pop
        getlocal2; increment_i; setlocal2
        Test: getlocal2; getlocal0; getproperty @customItems; getproperty @length; iflt Loop
        getlocal1; returnvalue""",
        names,
        stack=6,
        local=3,
    )

    enabled = ClassPatch(abc, 'flash.display.NativeMenuItem').name_of('enabled', 'getter')
    item.method(
        'clone',
        """findpropstrict @Item
        getlocal0; getproperty @caption
        getlocal0; getproperty @separatorBefore
        getlocal0; getproperty @enabled
        getlocal0; getproperty @visible
        constructprop @Item 4; returnvalue""",
        {**item.names(), 'Item': item.name, 'enabled': enabled},
        stack=5,
    )
    patch_interactive_object(abc, menu)


def patch_interactive_object(abc, menu):
    """InteractiveObject.contextMenu is null until it is set. AIR gives a text field a menu when asked for one; here only
    the handler of the right click does, so that the text field's own menu still opens."""
    interactive = ClassPatch(abc, 'flash.display.InteractiveObject')
    names = interactive.names_used('onContextMenuEvent')
    names['ContextMenu'] = menu.name
    names['menu'] = interactive.names_used('contextMenu', 'getter')['m_contextMenu']
    interactive.getter('contextMenu', 'getlocal0; getproperty @menu; returnvalue', names)
    for cls in abc.classes:  # (Stage overrides it)
        for trait in cls.traits:
            if abc.local(trait.name) == 'contextMenu' and trait.kind == 'getter':
                abc.methods[trait.ref].returns = menu.name
            if abc.local(trait.name) == 'contextMenu' and trait.kind == 'setter':
                abc.methods[trait.ref].params = [menu.name]
    for trait in interactive.cls.traits:
        if abc.local(trait.name) == 'm_contextMenu':
            trait.ref = menu.name
    interactive.method(
        'onContextMenuEvent',
        """getlocal1; callproperty @isDefaultPrevented 0; iftrue End
        getlocal0; getproperty @menu; coerce @ContextMenu; setlocal2
        getlocal2; pushnull; ifne Show
        getlocal0; callproperty @_isRichTextEditor 0; iffalse End
        findpropstrict @ContextMenu; constructprop @ContextMenu 0; coerce @ContextMenu; setlocal2
        Show: getlocal0; callproperty @_setContextMenuOwner 0; pop
        getlocal2; getlocal1; callproperty @dispatchContextMenuSelect 1; pop
        getlocal2; findpropstrict @stage; getproperty @stage
        getlocal1; getproperty @stageX; getlocal1; getproperty @stageY; callproperty @display 3; pop
        getlocal1; callproperty @stopPropagation 0; pop
        End: returnvoid""",
        names,
    )


# ---- things a desktop has


def patch_ime(abc):
    """Input method editors exist on every desktop, though none is active; setting the mode then throws."""
    ime = ClassPatch(abc, 'flash.system.IME')
    errors = ClassPatch(abc, 'flash.printing.PrintJob').names_used('start')
    ime.getter('isSupported', 'pushtrue; returnvalue', static=True)
    ime.setter('conversionMode', throw_error('Error', 2063) + 'returnvoid', errors, static=True)
    ime.getter('conversionMode', "pushstring 'UNKNOWN'; returnvalue", static=True)


def patch_print_job(abc):
    """start() answers as when the visitor closes the print dialog."""
    job = ClassPatch(abc, 'flash.printing.PrintJob')
    errors = {**job.names_used('start'), **job.names_used('addPage')}
    job.getter('isSupported', 'pushtrue; returnvalue', static=True)
    job.getter('orientation', "pushstring '0'; returnvalue")
    job.method('start', 'pushfalse; returnvalue')
    job.method('start2', 'pushfalse; returnvalue')
    job.method('send', 'returnvoid')
    job.method('addPage', throw_error('Error', 2057) + 'returnvoid', errors)  # an Error, not an IOError


def patch_audio_devices(abc):
    manager = ClassPatch(abc, 'flash.media.AudioDeviceManager')
    names = {
        'manager': manager.slot('manager', manager.name, static=True),
        'Manager': manager.name,
        'getInstance': manager.name_of('getInstance', static=True),
    }
    manager.getter('isSupported', 'pushtrue; returnvalue', static=True)
    manager.getter(
        'audioDeviceManager',
        """findpropstrict @manager; getproperty @manager; iftrue Have
        findpropstrict @manager; findpropstrict @getInstance; callproperty @getInstance 0; coerce @Manager
        setproperty @manager
        Have: findpropstrict @manager; getproperty @manager; returnvalue""",
        names,
        static=True,
        stack=3,
    )
    manager.getter('deviceNames', 'newarray 0; returnvalue')
    manager.getter('selectedDeviceIndex', 'pushbyte 0; returnvalue')
    manager.setter('selectedDeviceIndex', 'returnvoid')


# ---- events


def patch_to_string(abc, event, dropped, add_args=False):
    """Changes the fields that an event's toString() prints."""
    cls = ClassPatch(abc, 'flash.events.' + event)
    method = cls.index('toString')
    code = abc.instructions(method)
    calls = [
        i
        for i, (_, name, text) in enumerate(code)
        if name == 'callproperty' and text.startswith('formatToString')
    ]
    assert len(calls) == 1, event
    call = calls[0]
    first = call - int(code[call][2].split()[-1])
    assert all(name == 'pushstring' for _, name, _ in code[first:call]), event
    fields = [text.strip("'") for _, _, text in code[first:call]]
    assert set(dropped) <= set(fields), (event, fields)
    fields = [name for name in fields if name not in dropped]
    if add_args:
        fields.insert(fields.index('phase') + 1, 'args')
    source = (
        ''.join(f"pushstring '{name}'; " for name in fields) + f'callproperty @formatToString {len(fields)}'
    )
    abc.splice(method, code[first][0], code[call + 1][0], source, abc.names_used(method))


def patch_events(abc):
    """AIR's events print fields that Flash Player's don't have (or don't print), and Flash Player asks the two gesture
    events for a field "args" that is not there."""
    for event in ('ErrorEvent', 'AsyncErrorEvent', 'IOErrorEvent', 'SecurityErrorEvent'):
        patch_to_string(abc, event, ['errorID'])
    keys = ['commandKey', 'controlKey']
    patch_to_string(abc, 'FocusEvent', ['direction'])
    patch_to_string(abc, 'KeyboardEvent', keys)
    patch_to_string(abc, 'MouseEvent', [*keys, 'clickCount'])
    patch_to_string(abc, 'GestureEvent', keys)
    patch_to_string(abc, 'PressAndTapGestureEvent', keys, add_args=True)
    patch_to_string(abc, 'TransformGestureEvent', [*keys, 'velocity'], add_args=True)
    patch_to_string(abc, 'TouchEvent', [*keys, 'timestamp', 'touchIntent', 'isTouchPointCanceled'])


# ---- the clipboard

WEB_FORMATS = ['TEXT_FORMAT', 'HTML_FORMAT', 'RICH_TEXT_FORMAT']
APP_FORMATS = ['URL_FORMAT', 'BITMAP_FORMAT', 'FILE_LIST_FORMAT', 'FILE_PROMISE_LIST_FORMAT']


def refuse_app_formats(abc, clipboard):
    """The clipboard of a web movie takes text, HTML and rich text; files, bitmaps and links are the application's."""
    # AIR's code: if (format == ClipboardFormats.FILE_PROMISE_LIST_FORMAT) return false
    for member, load_format in (('setData', 'getlocal1'), ('setDataHandler', 'getscopeobject 1; getslot 1')):
        method = clipboard.index(member)
        code = abc.instructions(method)
        names = abc.names_used(method)
        names.update((name, qname(abc, name)) for name in ('URL_FORMAT', 'BITMAP_FORMAT', 'FILE_LIST_FORMAT'))
        load = [part.split()[0] for part in load_format.split('; ')]
        compare = next(i for i, x in enumerate(code) if x[1:] == ('getproperty', 'FILE_PROMISE_LIST_FORMAT'))
        first = compare - 2 - len(load)
        expected = [*load, 'findpropstrict', 'getproperty', 'getproperty', 'equals']
        assert [name for _, name, _ in code[first : compare + 2]] == expected, (
            member,
            code[first : compare + 2],
        )
        refuse = next(i for i in range(compare, len(code)) if code[i][1] == 'pushfalse')
        tests = ''.join(
            f'{load_format}; findpropstrict @ClipboardFormats; getproperty @ClipboardFormats; getproperty @{name}; '
            'ifeq Refuse; '
            for name in ('URL_FORMAT', 'FILE_LIST_FORMAT', 'BITMAP_FORMAT', 'FILE_PROMISE_LIST_FORMAT')
        )
        source = tests + 'jump Accept; Refuse: pushfalse; returnvalue; Accept: nop'
        abc.splice(method, code[first][0], code[refuse][0], source, names)

        # AIR's "return false" is left behind the nop
        code = abc.instructions(method)
        accept = next(i for i, x in enumerate(code) if x[1] == 'nop' and code[i - 1][1] == 'returnvalue')
        assert [name for _, name, _ in code[accept + 1 : accept + 3]] == ['pushfalse', 'returnvalue']
        abc.splice(method, code[accept + 1][0], code[accept + 3][0], '', {})

    method = clipboard.index('initFormatMap', static=True)
    code = abc.instructions(method)
    assert [text for _, _, text in code if text.endswith('_FORMAT')] == WEB_FORMATS + APP_FORMATS
    calls = [
        i for i, (_, name, text) in enumerate(code) if name == 'callproperty' and 'addFormatMapping' in text
    ]
    assert len(calls) == len(WEB_FORMATS + APP_FORMATS)
    abc.splice(method, code[calls[len(WEB_FORMATS) - 1] + 2][0], code[calls[-1] + 2][0], '', {})


class ClipboardCode:
    """Pieces of code for Clipboard's methods. Everything but text, which goes to the page's clipboard
    (native/platform/page/capabilities.c), stays in the object: the native names in order, their values and their handlers.
    A piece takes the code that pushes the format's native name, such as "getlocal1"."""

    RESET = (
        'getlocal0; newarray 0; setproperty @names; '
        'getlocal0; newobject 0; setproperty @values; '
        'getlocal0; newobject 0; setproperty @handlers; '
    )
    # putURL and getURL, which a web movie can't reach any more, do the natives' security checks: a user's action, a paste
    CHECK_WRITE = "getlocal0; pushstring ''; callproperty @putURL 1; pop; "
    CHECK_READ = 'getlocal0; callproperty @getURL 0; pop; '

    def __init__(self):
        self.numbers = itertools.count()

    def label(self, name):
        return f'{name}{next(self.numbers)}'

    def add_name(self, push_format):
        """names.push(format), if it isn't there"""
        have = self.label('Have')
        return (
            f'getlocal0; getproperty @names; {push_format}; callproperty @indexOf 1; pushbyte 0; ifge {have}; '
            f'getlocal0; getproperty @names; {push_format}; callproperty @push 1; pop; {have}: '
        )

    def store(self, push_format, push_value, into='values', other='handlers'):
        return (
            self.add_name(push_format)
            + f'getlocal0; getproperty @{into}; {push_format}; {push_value}; setproperty @index; '
            + f'getlocal0; getproperty @{other}; {push_format}; deleteproperty @index; pop; '
        )

    def fetch(self, push_format, local):
        """local = the value of the format, after its handler, which is called once"""
        ready = self.label('Ready')
        return (
            self.CHECK_READ
            + f'getlocal0; getproperty @handlers; {push_format}; getproperty @index; coerce @Function; setlocal {local}; '
            f'getlocal {local}; iffalse {ready}; '
            f'getlocal0; getproperty @handlers; {push_format}; deleteproperty @index; pop; '
            f'getlocal {local}; pushnull; call 0; pop; '
            f'{ready}: getlocal0; getproperty @values; {push_format}; getproperty @index; setlocal {local}; '
        )

    def forget(self, push_format):
        """Uses local 2"""
        absent = self.label('Absent')
        return (
            f'getlocal0; getproperty @names; {push_format}; callproperty @indexOf 1; convert_i; setlocal2; '
            f'getlocal2; pushbyte 0; iflt {absent}; '
            'getlocal0; getproperty @names; getlocal2; pushbyte 1; callproperty @splice 2; pop; '
            f'getlocal0; getproperty @values; {push_format}; deleteproperty @index; pop; '
            f'getlocal0; getproperty @handlers; {push_format}; deleteproperty @index; pop; '
            f'{absent}: '
        )

    @staticmethod
    def copy_bytes(source, target):
        """local target = a copy of the ByteArray in local source"""
        return (
            f'findpropstrict @ByteArray; constructprop @ByteArray 0; coerce @ByteArray; setlocal {target}; '
            f'getlocal {target}; getlocal {source}; callproperty @writeBytes 1; pop; '
            f'getlocal {target}; pushbyte 0; setproperty @position; '
        )

    @staticmethod
    def push_prefix(name):
        return f'findpropstrict @ClipboardFormats; getproperty @ClipboardFormats; getproperty @{name}; '

    def strip_prefix(self, name):
        """Takes a prefix off the name in local 3"""
        prefix = self.push_prefix(name)
        return (
            f'getlocal3; {prefix} callproperty @indexOf 1; pushbyte 0; ifne {name}; '
            f'getlocal3; {prefix} getproperty @length; callproperty @substr 1; coerce_s; setlocal3; {name}: '
        )


def patch_clipboard(abc):
    clipboard = ClassPatch(abc, 'flash.desktop.Clipboard')
    refuse_app_formats(abc, clipboard)

    array, any_object = qname(abc, 'Array'), qname(abc, 'Object')
    names = clipboard.names()
    for member in ('convertFlashFormat', 'hasFormat', 'setData'):
        names.update(clipboard.names_used(member))
    names.update(
        names=clipboard.slot('names', array),
        values=clipboard.slot('values', any_object),
        handlers=clipboard.slot('handlers', any_object),
        Array=array,
        Function=clipboard.names_used('convertNativeFormat')['Function'],
        substr=clipboard.names_used('convertNativeFormat')['substr'],
        ByteArray=clipboard.names_used('putSerialization')['ByteArray'],
        index=index_name(abc),
        **{name: as3_name(abc, name) for name in ('push', 'length', 'splice', 'writeBytes', 'position')},
    )
    code = ClipboardCode()
    text, html, rich_text = "pushstring 'air:text'", "pushstring 'air:html'", "pushstring 'air:rtf'"

    constructor = clipboard.cls.constructor
    end = abc.instructions(constructor)[-1][0]
    abc.splice(constructor, end, end + 1, code.RESET + 'returnvoid', names)
    abc.body_of[constructor].max_stack = 4

    clipboard.method(
        'clear', f"getlocal0; pushstring ''; callproperty @putString 1; pop; {code.RESET} returnvoid", names
    )
    clipboard.method(
        'clearData',
        'getlocal1; pushnull; ifstrictne Given; '
        + throw_error('TypeError', 2007, 'format')
        + 'Given: '
        + code.CHECK_WRITE
        + f"getlocal1; {text}; ifne NotText; getlocal0; pushstring ''; callproperty @putString 1; pop; NotText: "
        + code.forget('getlocal1')
        + code.forget(code.push_prefix('REFERENCE_PREFIX') + 'getlocal1; add')
        + code.forget(code.push_prefix('SERIALIZATION_PREFIX') + 'getlocal1; add')
        + 'returnvoid',
        names,
        stack=5,
        local=3,
    )
    # Locals: 1 the answer, 2 an index, 3 a name. supportsFilePromise answers here whether the page's clipboard has text
    clipboard.getter(
        'formats',
        'newarray 0; coerce @Array; setlocal1; getlocal0; getproperty @supportsFilePromise; iftrue HasText; '
        + code.forget(text)
        + 'jump List; HasText: '
        + code.add_name(text)
        + 'List: pushbyte 0; setlocal2; jump Test; '
        + 'Loop: label; getlocal0; getproperty @names; getlocal2; getproperty @index; coerce_s; setlocal3; '
        + code.strip_prefix('REFERENCE_PREFIX')
        + code.strip_prefix('SERIALIZATION_PREFIX')
        + 'getlocal1; getlocal3; callproperty @indexOf 1; pushbyte 0; ifge Listed; '
        + 'getlocal1; getlocal3; callproperty @push 1; pop; '
        + 'Listed: getlocal2; increment_i; setlocal2; '
        + 'Test: getlocal2; getlocal0; getproperty @names; getproperty @length; iflt Loop; '
        + 'getlocal1; returnvalue',
        names,
        stack=5,
        local=4,
    )
    # Setting text fixes its place among the names
    convert = clipboard.index('convertFlashFormat')
    text_set = next(offset for offset, name, _ in abc.instructions(convert) if name == 'pushtrue')
    abc.splice(convert, text_set, text_set, 'getlocal0; getproperty @formats; pop; ', names)

    # A handler for text runs at once: a page can't fill the system's clipboard later
    clipboard.method(
        'nativeSetHandler',
        code.CHECK_WRITE
        + f'getlocal1; {text}; ifne NotText; getlocal2; pushnull; call 0; pop; returnvoid; NotText: '
        + code.store('getlocal1', 'getlocal2', into='handlers', other='values')
        + 'returnvoid',
        names,
        stack=5,
    )

    def put(member, prepare, push_format, push_value, **sizes):
        source = code.CHECK_WRITE + prepare + code.store(push_format, push_value) + 'returnvoid'
        clipboard.method(member, source, names, stack=5, **sizes)

    def get(member, push_format, value, answer, **sizes):
        clipboard.method(member, code.fetch(push_format, value) + answer, names, stack=5, **sizes)

    def bytes_answer(local):
        return (
            f'getlocal {local}; iffalse None; {code.copy_bytes(local, local + 1)} getlocal {local + 1}; returnvalue; '
            'None: pushnull; returnvalue'
        )

    put('putObjectReference', '', 'getlocal1', 'getlocal2')
    get('getObjectReference', 'getlocal1', 2, 'getlocal2; returnvalue', local=3)
    put('putHTML', '', html, 'getlocal1')
    get('getHTML', html, 1, 'getlocal1; coerce_s; returnvalue', local=2)
    put('putRTF', code.copy_bytes(1, 2), rich_text, 'getlocal2', local=3)
    get('getRTF', rich_text, 1, bytes_answer(1), local=3)
    put('putByteArray', code.copy_bytes(2, 3), 'getlocal1', 'getlocal3', local=4)
    get('getByteArray', 'getlocal1', 2, bytes_answer(2), local=4)


def patch(abc):
    patch_context_menu(abc)
    patch_ime(abc)
    patch_print_job(abc)
    patch_audio_devices(abc)
    patch_events(abc)
    patch_clipboard(abc)
    # A User-Agent header stays among the request's headers (AIR moves it to URLRequest.userAgent)
    ClassPatch(abc, 'flash.net.URLRequest').method('filterRequestHeaders', 'pushtrue; returnvalue')
    ClassPatch(abc, 'flash.net.FileReference').getter('creator', 'pushnull; returnvalue')
    # TransformGestureEvent's velocity defaults to NaN
    constructor = abc.methods[abc.cls('flash.events.TransformGestureEvent').constructor]
    constructor.optional[-1] = (abc.add(abc.doubles, struct.pack('<d', float('nan'))), 6)

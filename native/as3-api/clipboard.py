"""flash.desktop.Clipboard as a web movie has it"""

import itertools

from class_patch import ClassPatch, as3_name, index_name, qname, throw_error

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
    # putURL and getURL, which a web movie can't reach any more, do the natives' security checks: a user's action, a
    # paste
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

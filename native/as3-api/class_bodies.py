"""Gives ActionScript classes that AIR for iOS ships as stubs, or that answer as an app, the bodies that make them do
what Flash Player's do. patch_avmglue.py calls patch() after flash_api.py.
"""

import struct

from class_patch import ClassPatch, as3_name, index_name, throw_error
from clipboard import patch_clipboard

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

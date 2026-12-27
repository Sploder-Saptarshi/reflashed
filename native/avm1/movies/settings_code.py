"""The code that runs before the Settings movie's own. It stands in for what the movie gets from Flash Player's
SettingsManager; the page (src/settings/) gives the values as FlashVars, and gets the answers as addresses to open.
"""

from actions import (
    UNDEFINED,
    add,
    both,
    call,
    call_method,
    do,
    equals,
    function,
    get_url,
    give,
    less,
    member,
    negate,
    set_member,
    set_variable,
    unless,
    variable,
)

ANSWER_ADDRESS = 'http://reflashed-settings.invalid/'  # the page intercepts it (src/settings/)


def number(value):
    return call('Number', value)


def boolean(value):
    return equals(value, 'true')


def text(value):
    return value


# The settings of the player and of the site, which the page keeps (src/settings/record.ts). In Flash Player they are
# two SharedObjects that SettingsAccess and the movie share. By variable: the prefix of its FlashVars, and its settings
SETTINGS = {
    'fwPlayer': (
        'ps_',
        {
            'panel': number,
            'gain': number,
            'echosuppression': boolean,
            'safefullscreen': boolean,
            'defaultMicrophone': text,
            'defaultCamera': text,
            'defaultAudio': text,
        },
    ),
    'fwDomain': (
        'ds_',
        {
            'klimit': number,
            'allow': boolean,
            'allowSecure': boolean,
            'always': boolean,
            'alwaysSecure': boolean,
        },
    ),
}


def input_state():
    """inputState, the object in which the movie looks for what to show"""
    state = variable('inputState')
    yield set_variable('inputState', call('Object'))
    for name in ('Mode', 'kcurrent'):
        yield set_member(state, name, number(variable('is_' + name)))
    for name in ('domain', 'url', 'scope'):
        yield set_member(state, name, variable('is_' + name))
    yield set_member(state, 'secure', boolean(variable('is_secure')))
    for name in ('isPrivate', 'showNativeDialog', 'isAOL', 'useCGI'):
        yield set_member(state, name, False)


def settings():
    """The objects of SETTINGS, and a SharedObject.getLocal that returns them"""
    for shared_object, (prefix, conversions) in SETTINGS.items():
        yield set_variable(shared_object, call('Object'))
        yield set_member(variable(shared_object), 'data', call('Object'))
        for name, convert in conversions.items():
            given = variable(prefix + name)
            data = member(variable(shared_object), 'data')
            # one that was never set stays undefined
            yield unless(equals(given, UNDEFINED), set_member(data, name, convert(given)))
    # the movie finds this SharedObject before the player's own, as it is on the main timeline
    yield set_variable('SharedObject', call('Object'))
    get_local = function(
        ['name', 'path'],
        unless(equals(variable('name'), 'settings'), give(variable('fwDomain'))),
        give(variable('fwPlayer')),
    )
    yield set_member(variable('SharedObject'), 'getLocal', get_local)


def report():
    """fwReport tells the page if the movie has an answer (AlertResponse: 'klimit', 'allow', 'ok') or changed a setting."""
    state = ['']
    for shared_object, (prefix, conversions) in SETTINGS.items():
        for name in conversions:
            value = member(variable(shared_object), 'data', name)
            state += ['&%s%s=' % (prefix, name), call('escape', value)]

    answer, now = variable('AlertResponse'), variable('fwNow')
    has_nothing = both(equals(answer, UNDEFINED), equals(now, variable('fwState')))
    yield set_variable(
        'fwReport',
        function(
            [],
            set_variable('fwNow', add(*state)),
            unless(
                has_nothing,
                set_variable('fwState', now),
                get_url(add(ANSWER_ADDRESS, answer, '?', now), '_self'),
                set_variable('AlertResponse', UNDEFINED),
            ),
        ),
    )


def player_functions():
    """What the movie asks of the player"""
    # an AlertResponse with a query, { query: "defaultMicrophone" }, is answered at once
    now = variable('now')
    answer_query = function(
        ['name', 'was', 'now'],
        unless(equals(member(now, 'query'), UNDEFINED), set_member(now, 'response', variable('is_mic'))),
        give(now),
    )
    yield do(call('watch', 'AlertResponse', answer_query))

    # Whether the whole panel can be seen, with nothing over it (SettingsManager::VisibleProc). The page shows it above
    # everything. The movie ignores clicks until it has got true 10 times
    yield set_member(variable('_root'), 'CheckVisibility', function(['w', 'h'], give(True)))

    # It makes a domain fit for HTML text. The page gives location.hostname, which has nothing to escape
    security = member(variable('System'), 'security')
    yield set_member(security, 'escapeDomain', function(['d'], give(variable('d'))))

    # The help button calls this in place of getHelpURL (copy_movies.py). The page opens Global Settings
    yield set_variable('fwHelpPage', function([], set_variable('AlertResponse', 'help')))


def devices():
    """fwDevices renews the menu of microphones or cameras while its tab is open: the browser tells their names only once
    it has permission. The page has the device in use come first."""

    def renew(device_class, menu, tab):
        names, joined, menu = variable('fwL'), variable('fwJ'), variable(menu)
        title = member(menu, 'sel', 'title')
        first = member(names, 0)

        def lines(value):
            return add('\n', value, '\n')

        place = call_method(lines(joined), 'indexOf', lines(member(title, 'text')))
        is_listed = negate(less(place, 0))
        return unless(
            negate(equals(variable('cont'), tab)),
            set_variable('fwL', member(variable(device_class), 'names')),
            set_variable('fwJ', call_method(names, 'join', '\n')),
            unless(
                equals(joined, variable('fwNames')),
                do(call('killClips', menu)),
                set_variable('fwNames', joined),
                set_member(menu, 'myList', names),
                unless(
                    is_listed,
                    set_member(title, 'text', first),
                    set_member(menu, 'selected', first),
                ),
            ),
        )

    microphones = renew('Microphone', 'micmenu', 'microphone')
    yield set_variable('fwDevices', function([], microphones, renew('Camera', 'cammenu', 'camera')))


def timers():
    yield do(call('setInterval', variable('fwReport'), 20))
    yield do(call('setInterval', variable('fwDevices'), 100))


def code():
    parts = (input_state, settings, report, player_functions, devices, timers)
    return b''.join(statement for part in parts for statement in part())

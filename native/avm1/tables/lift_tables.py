"""Lifts ActionScript 1 and 2 with fp35lift, and makes the table it needs for that.

  W=<work folder> python3 -I lift_tables.py <fp35lift> <Flash Player 35's arm64 program> <folder>

fp35lift says what it does not know: a function, a field, a type. This answers from the facts about both players, runs it
again, and so on until it lifts everything. The folder has the disassembly and the result of match_fields.py; it gets the
table (fp35.tsv), the last run's messages (fp35lift.log) and the lifted code (fp35.bc).

A row of the table: kind, key, armv7, value, witness, note. By kind:
  lift     a function to lift, as AIR does not have it; its type
  call     a function that is not to be lifted: what to call instead (calls.tsv)
  data     a variable
  result   the class that a function returns by value
  sizeof   the size of a class whose objects are in a frame
  field    where a field is in AIR's structures (field_rows.py)
  vtable   the table of virtual functions of a class
"""

import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from air import Air
from field_rows import FieldRows, Row, Use, field_key, is_float, width_of
from flash_player import FlashPlayer
from names import WRAPPER, mangled_scope, mangled_vtable

ROOT = '_ZN10CorePlayer15HandleDoActionsEb'  # it runs ActionScript 1 and 2. AIR has a stub for it
MOST_ROUNDS = 30

FIXED_ROWS = [
    ('lift', ROOT, Row('-', '-', '-', 'AVM1: AIR has a stub')),
    ('call', '__stack_chk_fail', Row('-', 'trap', '-', 'noreturn')),
    ('call', '__clang_call_terminate', Row('-', 'trap', '-', 'noreturn')),
    ('call', '_Unwind_Resume', Row('-', 'trap', '-', 'unwinding: AIR builds without exceptions')),
    # logged, and the code goes on, as in Flash Player (native/platform/script/avm1.c)
    ('call', '_Z12mpi_debugstrPKc', Row('-', 'void (ptr)', '-', 'a failed FP35 debug assert: logged')),
    ('call', '__chkstk_darwin', Row('-', 'probe', '-', 'stack probe')),
    ('data', '__stack_chk_guard', Row('-', 'word', '-', 'stack protector guard')),
]


def read_table(name):
    with open(os.path.join(HERE, name)) as lines:
        for line in lines:
            if line.strip() and not line.startswith('#'):
                yield line.rstrip('\n').split('\t')


class LayoutFixes:
    """layout_fixes.tsv"""

    def __init__(self):
        self.fields = {}  # (type, offset): (path, value, evidence)
        self.witnesses = {}  # the same: a function
        self.sizes = {}  # type: (size, function, evidence)
        for kind, *values in read_table('layout_fixes.tsv'):
            if kind == 'field':
                class_name, offset, path, value, function, evidence = values
                self.fields[class_name, int(offset, 16)] = path, value, evidence
                self.witnesses[class_name, int(offset, 16)] = function
            else:
                class_name, size, _, _, function, evidence = values
                self.sizes[class_name] = size, function, evidence


class Table:
    def __init__(self, air, flash_player, field_map):
        self.air = air
        self.flash_player = flash_player
        self.arm64 = air.layouts('arm64')
        self.fixes = LayoutFixes()
        self.field_rows = FieldRows(air, flash_player, field_map, self.fixes.fields)
        self.rows = {}
        self.refused = set()  # keys of rows that fp35lift found to be wrong
        self.answers = [
            (re.compile(pattern), answer)
            for pattern, answer in [
                (r'.* calls (\S+), which AIR does not define and no lift or call row covers', self.lift),
                (
                    r'(\S+): 0x([0-9a-f]+) (\S+) [^:]*: no field row for (.+)\+0x([0-9a-f]+)(, whose address is taken)?',
                    self.add_field,
                ),
                (
                    r'(\S+): \S+ \S+ [^:]*: passes a pointer to (.+?) to \S+, whose parameter \d+ is a (.+)\*',
                    self.add_base_class,
                ),
                (
                    r'(\S+): 0x([0-9a-f]+) .*: x0 is read whole, but only its low 32 bits are defined.*',
                    self.add_reference_result,
                ),
                (
                    r'(\S+): .*the frame object at -?\d+ is a (.+), which no sizeof row describes.*',
                    self.add_size,
                ),
            ]
        ]
        self._add_known_rows()

    def add(self, kind, key, row):
        if (kind, key) not in self.refused:
            self.rows.setdefault((kind, key), row)

    def write(self, path):
        with open(path, 'w') as file:
            for (kind, key), row in sorted(self.rows.items()):
                file.write('\t'.join([kind, key, *row]) + '\n')

    def _add_known_rows(self):
        for kind, key, row in FIXED_ROWS:
            self.add(kind, key, row)
        for kind, key, *row in read_table('calls.tsv'):
            self.add(kind, key, Row(*row))
        for class_name, offset in sorted(self.fixes.fields):
            self._add_fixed_field(class_name, offset, self.fixes.witnesses[class_name, offset])
        for class_name, (size, function, evidence) in self.fixes.sizes.items():
            self._add_size(class_name, size, function, 'layout_fixes: ' + evidence)

    def _add_fixed_field(self, class_name, offset, function):
        row = self.field_rows.find(Use(function, class_name, offset, 0, False, False, None))
        self.add('field', field_key(class_name, offset), row)

    # The answers to fp35lift's problems

    def answer(self, problem):
        for pattern, answer in self.answers:
            match = pattern.fullmatch(problem)
            if match:
                answer(*match.groups())
                return

    def drop_refused_row(self, message):
        """If fp35lift refused the table for a row that the witnesses do not bear out: drops it. Whether it did"""
        match = re.match(r'fp35lift: \S+?: (\S+?): (?:FP35|AIR) witness', message)
        if not match:
            return False
        for kind in ('sizeof', 'field'):
            row = self.rows.pop((kind, match[1]), None)
            if row and not row.note.startswith('layout_fixes'):  # those get another witness: add_base_class
                self.refused.add((kind, match[1]))
        return True

    def lift(self, function):
        types = self.flash_player.type_of(function) if function in self.flash_player.functions else None
        if not types:
            return
        arm64, armv7 = types
        self.add('lift', function, Row(armv7, arm64, '-', 'called by lifted code'))
        if 'sret' in arm64:
            class_name = self.flash_player.returned_class(function)
            if class_name:
                self.add('result', function, Row('-', class_name, '-', 'a class returned by value, in x8'))

    def add_field(self, function, address, opcode, class_name, offset, is_address):
        address, offset = int(address, 16), int(offset, 16)
        if offset == 0 and not is_address and self.flash_player.reads_vtable(function, address):
            self._add_vtable(class_name, function)
            return
        passed_as = self.flash_player.class_passed(function, address) if is_address else None
        use = Use(
            function, class_name, offset, width_of(opcode), is_float(opcode), bool(is_address), passed_as
        )
        row = self.field_rows.find(use)
        if row:
            self.add('field', field_key(class_name, offset), row)

    def _add_vtable(self, class_name, function):
        symbol = mangled_vtable(class_name)
        if symbol in self.air.vtables:
            note = 'virtual calls go to the slot of the same function in AIR'
            place = '%s:%s' % (self.air.vtables[symbol], symbol)
            self.add('vtable', class_name, Row(place, '-', function, note))

    def add_base_class(self, function, class_name, base):
        if class_name.endswith('*'):
            return
        if (class_name, 0) in self.fixes.fields:
            self._add_fixed_field(class_name, 0, function)
            return
        for derived, row in self.field_rows.base_classes(class_name, base, function):
            if (derived, 0) not in self.fixes.fields:
                self.add('field', field_key(derived, 0), row)
            inner = row.value.partition(':')[2]
            if derived != class_name and WRAPPER.match(inner):
                self._lift_calls_of_witness(row.witness.split()[0], inner)

    def _lift_calls_of_witness(self, witness, class_name):
        """fp35lift has to know the methods of the class that the witness calls, to see that it uses the class."""
        for callee in self.flash_player.callees(witness):
            is_known = callee in self.air.functions or ('call', callee) in self.rows
            if callee.startswith(mangled_scope(class_name)) and not is_known:
                self.lift(callee)

    def add_reference_result(self, function, address):
        callee = self.flash_player.last_call_before(function, int(address, 16))
        reference = self.flash_player.returned_reference(callee) if callee else None
        if reference:
            self.add('result', callee, Row('-', reference, '-', 'returns a one-pointer object by value'))

    def add_size(self, function, class_name):
        if WRAPPER.match(class_name):
            self._add_size(class_name, 8, function, 'one pointer')
            return
        size, _ = self.arm64.get(self.air.struct_named(class_name), (None, None))
        if size is not None:
            self._add_size(class_name, size, function, "arm64 size from AIR's arm64 slice")

    def _add_size(self, class_name, size, function, note):
        struct = self.air.struct_named(re.sub(r'<.*>$', '', class_name))
        allocation = self.air.allocation_of(struct)
        if allocation:
            self.add('sizeof', class_name, Row(struct, str(size), '%s %s' % (function, allocation), note))


def main():
    lifter, program, folder = sys.argv[1:]
    work = os.environ['W']

    def path(name):
        return os.path.join(folder, name)

    air = Air(os.path.join(work, 'facts'))
    with open(path('field-map.json')) as file:
        maps = json.load(file)
    field_map = {
        struct: {int(offset): air for offset, air in fields.items()} for struct, fields in maps.items()
    }
    table = Table(air, FlashPlayer(path('disassembly.txt'), air), field_map)

    command = [lifter, program, os.path.join(work, 'bitcode/armv7'), path('fp35.bc'), path('fp35.tsv')]
    for number in range(1, MOST_ROUNDS + 1):
        table.write(path('fp35.tsv'))
        run = subprocess.run([*command, '--prefix', 'fp35_'], capture_output=True, text=True)
        with open(path('fp35lift.log'), 'w') as log:
            log.write(run.stderr + run.stdout)
        if run.returncode == 0:
            print('round %d: lifted. %s' % (number, run.stdout.strip()[:200]))
            return
        before = len(table.rows)
        if not table.drop_refused_row(run.stderr):
            for line in run.stderr.splitlines():
                table.answer(line.removeprefix('fp35lift: '))
            if len(table.rows) == before:
                break
        problems = len(run.stderr.splitlines())
        print('round %d: %d problems, %d rows' % (number, problems, len(table.rows)))
    sys.exit('lift_tables: these problems have no answer:\n' + '\n'.join(run.stderr.splitlines()[:30]))


main()

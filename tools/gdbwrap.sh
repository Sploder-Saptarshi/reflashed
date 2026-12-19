#!/bin/sh
exec gdb -q -batch -ex "handle SIGUSR1 nostop noprint pass" -ex "handle SIGSEGV stop print" -ex run -ex "p \$_siginfo._sifields._sigfault.si_addr" -ex "x/4i \$pc" -ex "info registers" -ex "bt 12" -ex "info proc mappings" --args "$@" > ${GDBOUT:-/tmp}/gdb_$$.txt 2>&1

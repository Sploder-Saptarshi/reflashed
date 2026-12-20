#!/bin/bash
# cc.sh <tu> [extra flags...]: i386 syntax-only compile of avmplus headers
INC=$(cat /tmp/lay/inc.txt); V=13; tu=$1; shift
clang++ -m32 -nostdinc++ -isystem /usr/include/c++/$V -isystem /usr/include/x86_64-linux-gnu/c++/$V -isystem /tmp/lay/fake -isystem /usr/include/x86_64-linux-gnu -std=gnu++98 -fsyntax-only -w -DAVMSHELL_BUILD -DAVMPLUS_UNIX -DUNIX -Dlinux -DUSE_PTHREAD_MUTEX $INC "$@" $tu

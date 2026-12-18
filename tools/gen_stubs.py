#!/usr/bin/env python3
"""Generate weak default stubs for all imports: GUI-ish ones trace+return 0, the rest trap."""
import re, sys
g = sys.argv[1]
names = re.findall(r'imp_(\w+)', open(f'{g}/imports.h').read())
gui = re.compile(r'^_?(gtk|gdk|g_|pango|atk|cairo|X|Fc|FT_|NSS|CERT|PR_|PORT|SSL|SEC|PK11|PL_|DER_|ATOB|iconv|dl)')
out = ['#include "rt.h"', 'void rt_log_import(const char *n);']
for n in names:
    if gui.match(n): out.append(f'__attribute__((weak)) void imp_{n}(void){{ rt_log_import("{n}"); eax=0; }}')
    else: out.append(f'__attribute__((weak)) void imp_{n}(void){{ rt_unimpl("import {n}",0); }}')
open(f'{g}/import_stubs.c', 'w').write('\n'.join(out) + '\n')

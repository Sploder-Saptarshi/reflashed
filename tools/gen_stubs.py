#!/usr/bin/env python3
"""Generate weak default stubs for all imports: GUI-ish ones trace+return 0, the rest trap."""
import re, sys
g = sys.argv[1]
names = re.findall(r'imp_(\w+)', open(f'{g}/imports.h').read())
gui = re.compile(r'^_?(gtk|gdk|g_|pango|atk|cairo|X|Fc|FT_|NSS|CERT|PR_|PORT|SSL|SEC|PK11|PL_|DER_|ATOB|iconv|dl)')
out = ['#include "rt.h"', 'void rt_log_import(const char *n);', 'u32 rt_type_id(const char *n);', 'u32 rt_obj(void);']
for n in names:
    if gui.match(n):
        if n.endswith('_get_type'): body = f'eax=rt_type_id("{n}");'
        elif re.match(r'^(gtk|gdk|pango|cairo)_.*_new(_|$)', n) or re.match(r'^(gtk|gdk)_.*_(get_default|get_child|get_attach_widget|get_toplevel|get_window|get_parent|get_screen)$', n): body = 'eax=rt_obj();'
        elif n in ('g_type_check_instance_cast', 'g_object_ref', 'g_object_ref_sink', 'g_type_check_class_cast'): body = 'eax=LD32(esp+4);'
        elif n in ('g_type_check_instance_is_a', 'g_type_check_instance_type'): body = 'eax=1;'
        elif re.match(r'^g_signal_connect', n): body = 'eax=1;'
        else: body = 'eax=0;'
        out.append(f'__attribute__((weak)) void imp_{n}(void){{ rt_log_import("{n}"); {body} }}')
    else: out.append(f'__attribute__((weak)) void imp_{n}(void){{ rt_unimpl("import {n}",0); }}')
open(f'{g}/import_stubs.c', 'w').write('\n'.join(out) + '\n')

#!/usr/bin/env python3
"""Genera gen/imports.c (thunks de imports) y gen/relocs.c (relocaciones dinámicas).

Firma: tipo de retorno + argumentos. i=entero/puntero, f=float, d=double, v=void.
Por defecto: 'i' con 6 enteros (válido para casi todo en x86_64 y arm64, ambos LP64).
Las funciones marcadas como CUSTOM se implementan a mano en rt/libc_shim.c (nombre X_<import>).
"""
import sys, os
from elftools.elf.elffile import ELFFile

BIN, OUT = sys.argv[1], sys.argv[2]
elf = ELFFile(open(BIN, 'rb'))
dynsym = elf.get_section_by_name('.dynsym')

SIG = {
    # libm
    'atan2': 'ddd', 'ceil': 'dd', 'cos': 'dd', 'exp': 'dd', 'floor': 'dd', 'floorf': 'ff', 'fmod': 'ddd', 'ldexp': 'ddi',
    'logf': 'ff', 'pow': 'ddd', 'sin': 'dd', 'sqrt': 'dd', 'sqrtf': 'ff', 'trunc': 'dd', 'sincos': 'vdii', 'sincosf': 'vfii',
    # GL/AL con floats
    'glClearColor': 'vffff', 'alListenerf': 'vif', 'alSourcef': 'viif', 'alSource3f': 'viifff',
    'glUniform1fARB': 'vif', 'glUniform2fARB': 'viff', 'glUniform4fARB': 'viffff',
}
CUSTOM = set('''
__libc_start_main __printf_chk __sprintf_chk vsnprintf syscall __xstat __fxstat64 __ctype_tolower_loc __ctype_get_mb_cur_max
__newlocale __freelocale __duplocale __uselocale __nl_langinfo_l __strcoll_l __strxfrm_l __strftime_l __strtod_l __strtof_l strtold_l
__towlower_l __towupper_l __wctype_l __iswctype_l __wcscoll_l __wcsxfrm_l __wcsftime_l bindtextdomain gettext textdomain
__stack_chk_fail __cxa_atexit __pthread_key_create pthread_once dl_iterate_phdr __tls_get_addr qsort getpwuid popen pclose system
SDL_CreateThread glGetString SDL_GL_SetAttribute SDL_GL_ExtensionSupported SDL_ShowSimpleMessageBox SDL_CreateWindow SDL_GL_CreateContext SDL_GL_GetProcAddress alGetProcAddress SDL_JoystickGetGUID __gmon_start__
glBindTexture glDeleteTextures SDL_Delay SDL_GL_SwapWindow SDL_GL_GetDrawableSize SDL_InitSubSystem SDL_GameControllerGetButton SDL_GameControllerGetAxis SDL_JoystickIsHaptic SDL_HapticOpenFromJoystick SDL_HapticClose
SDL_HapticEffectSupported SDL_HapticNewEffect SDL_HapticRunEffect SDL_HapticUpdateEffect SDL_HapticRumbleSupported SDL_HapticRumbleInit SDL_HapticRumblePlay
_ITM_deregisterTMCloneTable _ITM_registerTMCloneTable _Jv_RegisterClasses exit abort
SteamAPI_Init SteamAPI_RegisterCallResult SteamAPI_RegisterCallback SteamAPI_RunCallbacks SteamAPI_Shutdown SteamAPI_UnregisterCallResult
SteamAPI_UnregisterCallback SteamApps SteamFriends SteamRemoteStorage SteamUGC SteamUser SteamUserStats SteamUtils
'''.split())
ALIAS = {
    '__memcpy_chk': 'memcpy', '__memmove_chk': 'memmove', '__stpcpy_chk': 'stpcpy', '__strcat_chk': 'strcat', '__strcpy_chk': 'strcpy',
    '__strncat_chk': 'strncat', '__strncpy_chk': 'strncpy', '_IO_getc': 'getc', 'fopen64': 'fopen', 'fseeko64': 'fseeko',
    'ftello64': 'ftello', 'lseek64': 'lseek',
}
DATA = {'stdout', 'stderr', 'stdin', '__new_handler'}

relplt = elf.get_section_by_name('.rela.plt')
plt_imports = []
for r in relplt.iter_relocations():
    plt_imports.append(dynsym.get_symbol(r['r_info_sym']).name.split('@')[0])

GPR = ['c->r[7]', 'c->r[6]', 'c->r[2]', 'c->r[1]', 'c->r[8]', 'c->r[9]']
CT = {'i': 'uint64_t', 'f': 'float', 'd': 'double', 'v': 'void'}

def san(n): return n.replace('.', '_').replace('@', '_')

lines = ['#include "../rt/shim.h"', '#include "decls.h"']
decl = []
for n in sorted(set(plt_imports)):
    s = san(n)
    if n in CUSTOM:
        lines.append('void I_%s(Cpu *c) { X_%s(c); c->r[4] += 8; }' % (s, s))
        decl.append('void X_%s(Cpu *c);' % s)
        continue
    sig = SIG.get(n, 'iiiiiiiiii')
    ret, args = sig[0], sig[1:]
    gi = fi = 0; av = []; at = []
    for a in args:
        if a == 'i':
            av.append(GPR[gi] if gi < 6 else 'LD64(c->r[4] + %d)' % (8 * (gi - 5))); gi += 1
        elif a == 'f': av.append('c->x[%d].f32[0]' % fi); fi += 1
        elif a == 'd': av.append('c->x[%d].f64[0]' % fi); fi += 1
        at.append(CT[a])
    target = ALIAS.get(n, n)
    fp = '((%s (*)(%s))H_%s)' % (CT[ret], ', '.join(at) or 'void', s)
    decl.append('extern void *H_%s;' % s)
    call = '%s(%s)' % (fp, ', '.join(av))
    if ret == 'i': body = 'c->r[0] = %s;' % call
    elif ret == 'f': body = '{ float r = %s; c->x[0].q[0] = 0; c->x[0].q[1] = 0; c->x[0].f32[0] = r; }' % call
    elif ret == 'd': body = '{ double r = %s; c->x[0].q[1] = 0; c->x[0].f64[0] = r; }' % call
    else: body = call + ';'
    lines.append('void *H_%s; void I_%s(Cpu *c) { %s c->r[4] += 8; }' % (s, s, body))
# tabla de resolución de punteros host (se rellena en runtime con dlsym)
lines.append('const struct { const char *imp; const char *host; void **slot; } rt_host_syms[] = {')
for n in sorted(set(plt_imports)):
    if n in CUSTOM: continue
    lines.append('{ "%s", "%s", &H_%s },' % (n, ALIAS.get(n, n), san(n)))
lines.append('{ 0, 0, 0 } };')
open(OUT + '/imports.c', 'w').write('\n'.join(lines[:2] + decl + lines[2:]) + '\n')

# ---- relocaciones
R = []
for secname in ('.rela.dyn', '.rela.plt'):
    sec = elf.get_section_by_name(secname)
    for r in sec.iter_relocations():
        t = r['r_info_type']; sym = dynsym.get_symbol(r['r_info_sym']) if r['r_info_sym'] else None
        name = sym.name.split('@')[0] if sym else ''
        val = sym['st_value'] if sym else 0
        R.append((r['r_offset'], t, name, val, r['r_addend']))
with open(OUT + '/relocs.c', 'w') as f:
    f.write('#include <stdint.h>\n#include <stddef.h>\n')
    f.write('typedef struct { uint64_t off; uint32_t type; const char *name; uint64_t val; int64_t add; } rt_reloc;\n')
    f.write('const rt_reloc rt_relocs[] = {\n')
    for o, t, n, v, a in R:
        f.write('{ 0x%x, %d, "%s", 0x%x, %d },\n' % (o, t, n, v, a))
    f.write('};\nconst unsigned rt_reloc_count = %d;\n' % len(R))
print('imports:', len(set(plt_imports)), 'custom:', len([n for n in set(plt_imports) if n in CUSTOM]), 'relocs:', len(R))

# gen/image.h: segmentos LOAD del ELF (se mapean en sus direcciones originales en tiempo de ejecución)
with open(BIN, 'rb') as f:
    _e = ELFFile(f)
    _segs = [s for s in _e.iter_segments() if s['p_type'] == 'PT_LOAD']
    with open(os.path.join(OUT, 'image.h'), 'w') as o:
        o.write('#pragma once\n#define IMG_SIZE %d\n#define IMG_NSEG %d\n' % (os.path.getsize(BIN), len(_segs)))
        o.write('static const struct { uint64_t va, off, filesz, memsz; int flags; } img_seg[] = {\n')
        for s in _segs:
            o.write('{ 0x%x, 0x%x, 0x%x, 0x%x, %d },\n' % (s['p_vaddr'], s['p_offset'], s['p_filesz'], s['p_memsz'], s['p_flags']))
        o.write('};\n')

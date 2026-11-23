#!/usr/bin/env python3
"""Recompilador estático x86_64 (ELF Linux) -> C para NOT A HERO (Chowdren).

Uso: recomp.py <binario> <dir_salida>
Genera:
  out/funcs_XX.c   funciones recompiladas (F_<addr>)
  out/table.c      tabla dirección->función para llamadas indirectas
  out/imports.txt  lista de imports usados (PLT)
"""
import sys, os, struct, bisect, collections
from elftools.elf.elffile import ELFFile
from capstone import *
from capstone.x86 import *

BIN, OUT = sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
f = open(BIN, 'rb'); raw = f.read(); elf = ELFFile(open(BIN, 'rb'))

segs = [(s['p_vaddr'], s['p_offset'], s['p_filesz']) for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD']
def rd_mem(addr, n):
    for va, off, sz in segs:
        if va <= addr and addr + n <= va + sz:
            return raw[off + addr - va: off + addr - va + n]
    return None

text = elf.get_section_by_name('.text'); TB = text['sh_addr']; TE = TB + text['sh_size']
plt = elf.get_section_by_name('.plt'); PB = plt['sh_addr']; PE = PB + plt['sh_size']
init = elf.get_section_by_name('.init'); fini = elf.get_section_by_name('.fini')
code_ranges = [(TB, TE), (init['sh_addr'], init['sh_addr'] + init['sh_size']), (fini['sh_addr'], fini['sh_addr'] + fini['sh_size'])]
def in_code(a): return any(b <= a < e for b, e in code_ranges)

# ---- PLT -> nombre de import
dynsym = elf.get_section_by_name('.dynsym')
relplt = elf.get_section_by_name('.rela.plt')
plt_names = {}
for i, r in enumerate(relplt.iter_relocations()):
    name = dynsym.get_symbol(r['r_info_sym']).name
    plt_names[PB + 16 * (i + 1)] = name

# ---- símbolos de función
symtab = elf.get_section_by_name('.symtab')
sym_funcs = {}
names = {}
for s in symtab.iter_symbols():
    if s['st_info']['type'] == 'STT_FUNC' and in_code(s['st_value']):
        a = s['st_value']
        if a not in sym_funcs or s['st_size'] > sym_funcs[a]:
            sym_funcs[a] = s['st_size']
        names.setdefault(a, s.name)
for sec in (init, fini):
    sym_funcs.setdefault(sec['sh_addr'], sec['sh_size'])
starts = sorted(sym_funcs)
# completar tamaños: hasta el siguiente símbolo (cubre huecos/padding)
regions = {}
for i, a in enumerate(starts):
    nxt = starts[i + 1] if i + 1 < len(starts) else TE
    end = max(a + sym_funcs[a], nxt) if nxt > a else a + sym_funcs[a]
    rng = next((r for r in code_ranges if r[0] <= a < r[1]))
    regions[a] = min(end, rng[1])

md = Cs(CS_ARCH_X86, CS_MODE_64); md.detail = True

# ---- punteros a código en datos (jump tables, vtables, callbacks)
data_ptrs = set()
for sec in elf.iter_sections():
    if sec['sh_type'] == 'SHT_PROGBITS' and sec.name in ('.rodata', '.data.rel.ro', '.data', '.init_array', '.fini_array', '.got', '.eh_frame_hdr') or sec.name == '.rodata':
        d = sec.data(); base = sec['sh_addr']
        for o in range(0, len(d) - 7, 8):
            v = struct.unpack_from('<Q', d, o)[0]
            if in_code(v): data_ptrs.add(v)

def region_of(a):
    i = bisect.bisect_right(starts, a) - 1
    if i < 0: return None
    s = starts[i]
    return s if a < regions[s] else None

# ---- decodificación por región
insn_cache = {}
def decode_region(s):
    if s in insn_cache: return insn_cache[s]
    e = regions[s]
    out = []
    a = s
    while a < e:
        got = False
        for ins in md.disasm(raw[a - segs[0][0]: e - segs[0][0]], a):
            out.append(ins); a = ins.address + ins.size; got = True
        if a < e:  # byte no decodificable: saltar
            a += 1
    insn_cache[s] = out
    return out

# entradas = funciones con símbolo + destinos de call/jmp que no son inicio + punteros en datos
entries = set(starts)
for p in data_ptrs:
    r = region_of(p)
    if r is not None: pass  # se añade como label o entrada más abajo

REG64 = ['rax', 'rcx', 'rdx', 'rbx', 'rsp', 'rbp', 'rsi', 'rdi'] + ['r%d' % i for i in range(8, 16)]
REGMAP = {}
for i, n in enumerate(REG64):
    REGMAP[n] = (i, 64, False)
for i, n in enumerate(['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi'] + ['r%dd' % i for i in range(8, 16)]):
    REGMAP[n] = (i, 32, False)
for i, n in enumerate(['ax', 'cx', 'dx', 'bx', 'sp', 'bp', 'si', 'di'] + ['r%dw' % i for i in range(8, 16)]):
    REGMAP[n] = (i, 16, False)
for i, n in enumerate(['al', 'cl', 'dl', 'bl', 'spl', 'bpl', 'sil', 'dil'] + ['r%db' % i for i in range(8, 16)]):
    REGMAP[n] = (i, 8, False)
for i, n in enumerate(['ah', 'ch', 'dh', 'bh']):
    REGMAP[n] = (i, 8, True)

U = {8: 'uint8_t', 16: 'uint16_t', 32: 'uint32_t', 64: 'uint64_t'}
S = {8: 'int8_t', 16: 'int16_t', 32: 'int32_t', 64: 'int64_t'}
MASK = {8: '0xffull', 16: '0xffffull', 32: '0xffffffffull', 64: '0xffffffffffffffffull'}

unimpl = collections.Counter()

class Ctx:
    def __init__(self, ins):
        self.ins = ins
        self.ops = ins.operands
        self.nxt = ins.address + ins.size

def regname(r): return md.reg_name(r)

def addr_expr(ins, op):
    m = op.mem
    parts = []
    if m.base != 0:
        bn = regname(m.base)
        if bn == 'rip':
            return '0x%xull' % ((ins.address + ins.size + m.disp) & 0xffffffffffffffff)
        idx, sz, hi = REGMAP[bn]
        parts.append(REG64[idx] if sz == 64 else '(uint64_t)(uint32_t)' + REG64[idx])
    if m.index != 0:
        idx, sz, hi = REGMAP[regname(m.index)]
        r = REG64[idx] if sz == 64 else '(uint64_t)(uint32_t)' + REG64[idx]
        parts.append(r if m.scale == 1 else '%s*%d' % (r, m.scale))
    if m.disp:
        parts.append('0x%xull' % (m.disp & 0xffffffffffffffff))
    e = '(' + ' + '.join(parts) + ')' if parts else '0ull'
    if m.segment != 0 and regname(m.segment) == 'fs':
        e = '(c->fsbase + %s)' % e
    if ins.addr_size == 4:
        e = '(uint64_t)(uint32_t)' + e
    return e

def rd(ins, op, bits=None):
    bits = bits or op.size * 8
    if op.type == X86_OP_REG:
        n = regname(op.reg)
        if n.startswith('xmm'):
            return 'c->x[%s].%s[0]' % (n[3:], {32: 'd', 64: 'q'}[bits])
        idx, sz, hi = REGMAP[n]
        if hi: return '(uint8_t)(%s >> 8)' % REG64[idx]
        return '(%s)%s' % (U[bits], REG64[idx])
    if op.type == X86_OP_IMM:
        return '(%s)0x%xull' % (U[bits], op.imm & int(MASK[bits][:-3], 16))
    if op.type == X86_OP_MEM:
        return 'LD%d(%s)' % (bits, addr_expr(ins, op))
    raise Exception('op')

def wr(ins, op, val, bits=None):
    bits = bits or op.size * 8
    if op.type == X86_OP_REG:
        n = regname(op.reg)
        if n.startswith('xmm'):
            k = n[3:]
            if bits == 32: return 'c->x[%s].q[0] = (uint32_t)(%s); c->x[%s].q[1] = 0;' % (k, val, k)
            return 'c->x[%s].q[0] = (uint64_t)(%s); c->x[%s].q[1] = 0;' % (k, val, k)
        idx, sz, hi = REGMAP[n]
        r = REG64[idx]
        if hi: return '%s = (%s & ~0xff00ull) | ((uint64_t)(uint8_t)(%s) << 8);' % (r, r, val)
        if sz == 64: return '%s = (uint64_t)(%s);' % (r, val)
        if sz == 32: return '%s = (uint64_t)(uint32_t)(%s);' % (r, val)
        return '%s = (%s & ~%s) | (uint64_t)(%s)(%s);' % (r, r, MASK[sz], U[sz], val)
    if op.type == X86_OP_MEM:
        return 'ST%d(%s, %s);' % (bits, addr_expr(ins, op), val)
    raise Exception('wr')

CC = {
    'o': 'of', 'no': '!of', 'b': 'cf', 'ae': '!cf', 'e': 'zf', 'ne': '!zf', 'be': '(cf||zf)', 'a': '(!cf&&!zf)',
    's': 'sf', 'ns': '!sf', 'p': 'pf', 'np': '!pf', 'l': '(sf!=of)', 'ge': '(sf==of)', 'le': '(zf||sf!=of)', 'g': '(!zf&&sf==of)',
}
CCALIAS = {'z': 'e', 'nz': 'ne', 'c': 'b', 'nc': 'ae', 'nae': 'b', 'nb': 'ae', 'na': 'be', 'nbe': 'a', 'nge': 'l', 'nl': 'ge', 'ng': 'le', 'nle': 'g', 'pe': 'p', 'po': 'np'}
def cc(s): return CC[CCALIAS.get(s, s)]

def szf(r, N): return 'zf = (%s)%s == 0; sf = (%s >> %d) & 1; pf = PAR(%s);' % (U[N], r, r, N - 1, r)

SYNC_DEF = ' '.join('c->r[%d] = %s;' % (i, n) for i, n in enumerate(REG64))
LOAD_DEF = ' '.join('%s = c->r[%d];' % (n, i) for i, n in enumerate(REG64))
SYNC = 'SYNC_();'
LOAD = 'LOAD_();'

class FuncGen:
    def __init__(self, entry, end, insns):
        self.entry, self.end, self.insns = entry, end, insns
        self.labels = set()
        self.lines = []
        self.uses_x87 = False

    def target_code(self, t, tail=True):
        """código para saltar a t (fuera de la función actual)"""
        if t in plt_names:
            return '{ %s I_%s(c); %s return; }' % ('c->r[4] = rsp; ' + SYNC, plt_names[t], '') if False else \
                '{ %s rt_import_tail(c, 0x%x); return; }' % (SYNC, t)
        need_entry(t)
        return '{ %s F_%x(c); return; }' % (SYNC, t)

func_entries = set()
pending = []
def need_entry(t):
    if t not in func_entries:
        func_entries.add(t); pending.append(t)

def gen_call(t_expr, direct):
    s = []
    s.append('rsp -= 8; ST64(rsp, RETADDR);')
    s.append(SYNC)
    s.append(t_expr)
    s.append(LOAD)
    return ' '.join(s)

def translate(fg, ins):
    m = ins.mnemonic
    ops = ins.operands
    a = ins.address; nxt = a + ins.size
    L = []
    def E(x): L.append(x)
    prefix = ''
    if m.startswith('lock '): prefix = 'lock'; m = m[5:]
    if m in ('repz ret', 'rep ret', 'bnd ret', 'notrack jmp'): m = m.split()[1]
    if m.startswith('rep ') or m.startswith('repe ') or m.startswith('repz ') or m.startswith('repne ') or m.startswith('repnz '):
        pre, m2 = m.split(); prefix = pre; m = m2
    N = ops[0].size * 8 if ops else 0

    if m in ('nop', 'endbr64', 'pause', 'prefetcht0', 'prefetchnta', 'fwait'):
        return L
    if m in ('mov', 'movabs'):
        if ops[0].type == X86_OP_REG and regname(ops[0].reg).startswith('xmm') or ops[1].type == X86_OP_REG and regname(ops[1].reg).startswith('xmm'):
            pass
        E(wr(ins, ops[0], rd(ins, ops[1], N))); return L
    if m == 'movzx':
        E(wr(ins, ops[0], '(%s)%s' % (U[N], rd(ins, ops[1])))); return L
    if m in ('movsx', 'movsxd'):
        sN = ops[1].size * 8
        E(wr(ins, ops[0], '(%s)(%s)(%s)%s' % (U[N], S[N], S[sN], rd(ins, ops[1])))); return L
    if m == 'lea':
        E(wr(ins, ops[0], addr_expr(ins, ops[1]))); return L
    if m in ('add', 'sub', 'cmp', 'and', 'or', 'xor', 'test', 'adc', 'sbb'):
        T = U[N]
        if prefix == 'lock' and m in ('add', 'sub', 'and', 'or', 'xor'):
            ad = addr_expr(ins, ops[0])
            fn = {'add': '__atomic_add_fetch', 'sub': '__atomic_sub_fetch', 'and': '__atomic_and_fetch', 'or': '__atomic_or_fetch', 'xor': '__atomic_xor_fetch'}[m]
            E('{ %s b = %s; %s r = %s((%s*)PTR(%s), b, __ATOMIC_SEQ_CST); %s a = %s; (void)a;' % (T, rd(ins, ops[1], N), T, fn, T, ad, T,
                {'add': '(%s)(r - b)' % T, 'sub': '(%s)(r + b)' % T}.get(m, 'r')))
            if m == 'add': E('cf = r < b; of = ((~(a ^ b)) & (a ^ r)) >> %d & 1;' % (N - 1))
            elif m == 'sub': E('cf = a < b; of = ((a ^ b) & (a ^ r)) >> %d & 1;' % (N - 1))
            else: E('cf = 0; of = 0;')
            E(szf('r', N) + ' }')
            return L
        same = (m == 'xor' or m == 'sub') and ops[0].type == X86_OP_REG and ops[1].type == X86_OP_REG and ops[0].reg == ops[1].reg
        if same:
            E(wr(ins, ops[0], '0')); E('cf = 0; of = 0; zf = 1; sf = 0; pf = 1;'); return L
        E('{ %s a = %s; %s b = %s;' % (T, rd(ins, ops[0], N), T, rd(ins, ops[1], N)))
        if m in ('add',):
            E('%s r = a + b; cf = r < a; of = ((~(a ^ b)) & (a ^ r)) >> %d & 1;' % (T, N - 1))
        elif m in ('sub', 'cmp'):
            E('%s r = a - b; cf = a < b; of = ((a ^ b) & (a ^ r)) >> %d & 1;' % (T, N - 1))
        elif m == 'adc':
            E('%s r = a + b + (%s)cf; cf = cf ? (r <= a) : (r < a); of = ((~(a ^ b)) & (a ^ r)) >> %d & 1;' % (T, T, N - 1))
        elif m == 'sbb':
            E('%s r = a - b - (%s)cf; cf = cf ? (a <= b) : (a < b); of = ((a ^ b) & (a ^ r)) >> %d & 1;' % (T, T, N - 1))
        else:
            op = {'and': '&', 'test': '&', 'or': '|', 'xor': '^'}[m]
            E('%s r = a %s b; cf = 0; of = 0;' % (T, op))
        E(szf('r', N))
        if m not in ('cmp', 'test'): E(wr(ins, ops[0], 'r'))
        E('}')
        return L
    if m in ('inc', 'dec'):
        T = U[N]
        E('{ %s a = %s; %s r = a %s 1; of = r == (%s)(1ull << %d) %s; %s %s }' % (
            T, rd(ins, ops[0]), T, '+' if m == 'inc' else '-', T, N - 1, '' if m == 'inc' else '- 1 + 1', szf('r', N), wr(ins, ops[0], 'r')))
        if m == 'dec':
            L[-1] = '{ %s a = %s; %s r = a - 1; of = a == (%s)(1ull << %d); %s %s }' % (T, rd(ins, ops[0]), T, T, N - 1, szf('r', N), wr(ins, ops[0], 'r'))
        return L
    if m == 'neg':
        T = U[N]
        E('{ %s a = %s; %s r = (%s)(0 - a); cf = a != 0; of = a == (%s)(1ull << %d); %s %s }' % (T, rd(ins, ops[0]), T, T, T, N - 1, szf('r', N), wr(ins, ops[0], 'r')))
        return L
    if m == 'not':
        E(wr(ins, ops[0], '~%s' % rd(ins, ops[0]))); return L
    if m in ('shl', 'sal', 'shr', 'sar', 'rol', 'ror'):
        T = U[N]; ST = S[N]
        cnt = rd(ins, ops[1], 8) if len(ops) > 1 else '1'
        mk = 63 if N == 64 else 31
        E('{ unsigned k = (%s) & %d; if (k) { %s a = %s; %s r;' % (cnt, mk, T, rd(ins, ops[0]), T))
        if m in ('shl', 'sal'):
            E('r = (%s)((uint64_t)a << k); cf = k <= %d ? ((uint64_t)a >> (%d - k)) & 1 : 0; of = ((r >> %d) & 1) ^ cf; %s' % (T, N, N, N - 1, szf('r', N)))
        elif m == 'shr':
            E('r = (%s)((uint64_t)a >> k); cf = ((uint64_t)a >> (k - 1)) & 1; of = (a >> %d) & 1; %s' % (T, N - 1, szf('r', N)))
        elif m == 'sar':
            E('r = (%s)((int64_t)(%s)a >> k); cf = ((int64_t)(%s)a >> (k - 1)) & 1; of = 0; %s' % (T, ST, ST, szf('r', N)))
        elif m == 'rol':
            E('unsigned kk = k %% %d; r = kk ? (%s)((a << kk) | (a >> (%d - kk))) : a; cf = r & 1; of = ((r >> %d) & 1) ^ cf;' % (N, T, N, N - 1))
        elif m == 'ror':
            E('unsigned kk = k %% %d; r = kk ? (%s)((a >> kk) | (a << (%d - kk))) : a; cf = (r >> %d) & 1; of = ((r >> %d) ^ (r >> %d)) & 1;' % (N, T, N, N - 1, N - 1, N - 2))
        E(wr(ins, ops[0], 'r') + ' } }')
        return L
    if m == 'imul':
        if len(ops) == 1:
            if N == 64:
                E('{ __int128 p = (__int128)(int64_t)rax * (int64_t)%s; rax = (uint64_t)p; rdx = (uint64_t)(p >> 64); cf = of = (p != (__int128)(int64_t)rax); }' % rd(ins, ops[0]))
            elif N == 32:
                E('{ int64_t p = (int64_t)(int32_t)rax * (int32_t)%s; rax = (uint32_t)p; rdx = (uint32_t)((uint64_t)p >> 32); cf = of = (p != (int32_t)p); }' % rd(ins, ops[0]))
            else:
                E('rt_unimpl(c, 0x%x, "imul1");' % a); unimpl['imul1.%d' % N] += 1
            return L
        src1 = rd(ins, ops[1]) if len(ops) == 3 else rd(ins, ops[0])
        src2 = rd(ins, ops[2], N) if len(ops) == 3 else rd(ins, ops[1], N)
        W = {16: 32, 32: 64, 64: 128}[N]
        WT = {32: 'int32_t', 64: 'int64_t', 128: '__int128'}[W]
        E('{ %s p = (%s)(%s)%s * (%s)(%s)%s; %s r = (%s)p; cf = of = (p != (%s)(%s)r); %s }' % (
            WT, WT, S[N], src1, WT, S[N], src2, U[N], U[N], WT, S[N], wr(ins, ops[0], 'r')))
        return L
    if m == 'mul':
        if N == 64:
            E('{ unsigned __int128 p = (unsigned __int128)rax * %s; rax = (uint64_t)p; rdx = (uint64_t)(p >> 64); cf = of = rdx != 0; }' % rd(ins, ops[0]))
        elif N == 32:
            E('{ uint64_t p = (uint64_t)(uint32_t)rax * %s; rax = (uint32_t)p; rdx = (uint32_t)(p >> 32); cf = of = (p >> 32) != 0; }' % rd(ins, ops[0]))
        else:
            E('rt_unimpl(c, 0x%x, "mul");' % a); unimpl['mul%d' % N] += 1
        return L
    if m in ('div', 'idiv'):
        if N == 64:
            if m == 'div':
                E('{ unsigned __int128 n = ((unsigned __int128)rdx << 64) | rax; uint64_t d = %s; rax = (uint64_t)(n / d); rdx = (uint64_t)(n %% d); }' % rd(ins, ops[0]))
            else:
                E('{ __int128 n = (__int128)(((unsigned __int128)rdx << 64) | rax); int64_t d = (int64_t)%s; rax = (uint64_t)(int64_t)(n / d); rdx = (uint64_t)(int64_t)(n %% d); }' % rd(ins, ops[0]))
        elif N == 32:
            if m == 'div':
                E('{ uint64_t n = ((uint64_t)(uint32_t)rdx << 32) | (uint32_t)rax; uint32_t d = %s; rax = (uint32_t)(n / d); rdx = (uint32_t)(n %% d); }' % rd(ins, ops[0]))
            else:
                E('{ int64_t n = (int64_t)(((uint64_t)(uint32_t)rdx << 32) | (uint32_t)rax); int32_t d = (int32_t)%s; rax = (uint32_t)(int32_t)(n / d); rdx = (uint32_t)(int32_t)(n %% d); }' % rd(ins, ops[0]))
        else:
            E('rt_unimpl(c, 0x%x, "div");' % a); unimpl['div%d' % N] += 1
        return L
    if m == 'cdq': E('rdx = (uint32_t)((int32_t)rax >> 31);'); return L
    if m == 'cqo': E('rdx = (uint64_t)((int64_t)rax >> 63);'); return L
    if m == 'cdqe': E('rax = (uint64_t)(int64_t)(int32_t)rax;'); return L
    if m == 'cwde': E('rax = (uint32_t)(int32_t)(int16_t)rax;'); return L
    if m == 'cwd': E('rdx = (rdx & ~0xffffull) | (uint16_t)((int16_t)rax >> 15);'); return L
    if m == 'push':
        E('{ uint64_t v = %s; rsp -= 8; ST64(rsp, v); }' % (rd(ins, ops[0], 64) if ops[0].type != X86_OP_IMM else '(uint64_t)(int64_t)%d' % ops[0].imm))
        return L
    if m == 'pop':
        E('{ uint64_t v = LD64(rsp); rsp += 8; %s }' % wr(ins, ops[0], 'v')); return L
    if m == 'leave':
        E('rsp = rbp; rbp = LD64(rsp); rsp += 8;'); return L
    if m == 'xchg':
        if ops[0].type == X86_OP_MEM or ops[1].type == X86_OP_MEM:
            mo, ro = (ops[0], ops[1]) if ops[0].type == X86_OP_MEM else (ops[1], ops[0])
            E('{ %s o = ATOMIC_XCHG(%s, %s, %s); %s }' % (U[N], U[N], addr_expr(ins, mo), rd(ins, ro), wr(ins, ro, 'o')))
        else:
            E('{ %s t0 = %s; %s t1 = %s; %s %s }' % (U[N], rd(ins, ops[0]), U[N], rd(ins, ops[1]), wr(ins, ops[0], 't1'), wr(ins, ops[1], 't0')))
        return L
    if m == 'xadd':
        T = U[N]
        if ops[0].type == X86_OP_MEM:
            E('{ %s b = %s; %s a = ATOMIC_XADD(%s, %s, b); %s r = a + b; cf = r < a; of = ((~(a ^ b)) & (a ^ r)) >> %d & 1; %s %s }' % (
                T, rd(ins, ops[1]), T, T, addr_expr(ins, ops[0]), T, N - 1, szf('r', N), wr(ins, ops[1], 'a')))
        else:
            E('{ %s a = %s; %s b = %s; %s r = a + b; cf = r < a; %s %s %s }' % (T, rd(ins, ops[0]), T, rd(ins, ops[1]), T, szf('r', N), wr(ins, ops[1], 'a'), wr(ins, ops[0], 'r')))
        return L
    if m == 'cmpxchg':
        T = U[N]
        E('{ %s exp = (%s)rax; %s des = %s; int ok = __atomic_compare_exchange_n((%s*)PTR(%s), &exp, des, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); zf = ok; if (!ok) { %s } }' % (
            T, T, T, rd(ins, ops[1]), T, addr_expr(ins, ops[0]), wr(ins, X86OpFake('eax' if N == 32 else 'rax'), 'exp') if False else ('rax = (uint64_t)(%s)exp;' % ('uint32_t' if N == 32 else 'uint64_t'))))
        return L
    if m.startswith('set'):
        E(wr(ins, ops[0], '(%s) ? 1 : 0' % cc(m[3:]), 8)); return L
    if m.startswith('cmov'):
        E(wr(ins, ops[0], '(%s) ? %s : %s' % (cc(m[4:]), rd(ins, ops[1], N), rd(ins, ops[0], N)))); return L
    if m == 'bt':
        E('cf = (%s >> (%s & %d)) & 1;' % (rd(ins, ops[0]), rd(ins, ops[1], N), N - 1)); return L
    if m == 'bsr':
        E('{ %s v = %s; zf = v == 0; if (v) { %s } }' % (U[N], rd(ins, ops[1]), wr(ins, ops[0], '%d - __builtin_clzll((uint64_t)v)' % 63))); return L
    if m == 'cpuid':
        E(SYNC); E('rt_cpuid(c);'); E(LOAD); return L
    # cadenas
    if m in ('stosq', 'stosd', 'stosb', 'movsq', 'movsd', 'movsb', 'movsw', 'stosw') and (not ops or ops[0].type == X86_OP_MEM and (len(ops) < 2 or ops[1].type != X86_OP_REG or m in ('stosq', 'stosd', 'stosb', 'stosw'))):
        sz = {'q': 8, 'd': 4, 'b': 1, 'w': 2}[m[-1]]
        if m.startswith('stos'):
            body = 'ST%d(rdi, rax); rdi += %d;' % (sz * 8, sz)
        else:
            body = 'ST%d(rdi, LD%d(rsi)); rdi += %d; rsi += %d;' % (sz * 8, sz * 8, sz, sz)
        if prefix in ('rep', 'repe', 'repz'):
            if m.startswith('stos') and sz == 1:
                E('memset((void*)PTR(rdi), (uint8_t)rax, rcx); rdi += rcx; rcx = 0;')
            elif m.startswith('movs'):
                E('memmove((void*)PTR(rdi), (void*)PTR(rsi), rcx * %d); rdi += rcx * %d; rsi += rcx * %d; rcx = 0;' % (sz, sz, sz))
            else:
                E('while (rcx) { %s rcx--; }' % body)
        else:
            E(body)
        return L
    if m == 'cmpsb' and prefix in ('repe', 'repz'):
        E('while (rcx) { uint8_t a = LD8(rsi), b = LD8(rdi); rsi++; rdi++; rcx--; uint8_t r = a - b; cf = a < b; of = ((a ^ b) & (a ^ r)) >> 7 & 1; %s if (!zf) break; }' % szf('r', 8))
        return L
    if m == 'scasb' and prefix in ('repne', 'repnz'):
        E('while (rcx) { uint8_t a = (uint8_t)rax, b = LD8(rdi); rdi++; rcx--; uint8_t r = a - b; cf = a < b; of = ((a ^ b) & (a ^ r)) >> 7 & 1; %s if (zf) break; }' % szf('r', 8))
        return L
    # ---------- SSE
    return translate_sse(ins, m, ops, E, L, a)

def X(op):
    n = regname(op.reg); assert n.startswith('xmm'), n
    return 'c->x[%s]' % n[3:]
def isx(op): return op.type == X86_OP_REG and regname(op.reg).startswith('xmm')

def src_f64(ins, op): return '%s.f64[0]' % X(op) if isx(op) else 'LDF64(%s)' % addr_expr(ins, op)
def src_f32(ins, op): return '%s.f32[0]' % X(op) if isx(op) else 'LDF32(%s)' % addr_expr(ins, op)
def src_x(ins, op): return X(op) if isx(op) else 'LDX(%s)' % addr_expr(ins, op)

def translate_sse(ins, m, ops, E, L, a):
    if m in ('movsd', 'movss'):
        k = 'f64' if m == 'movsd' else 'f32'
        q = 'q' if m == 'movsd' else 'd'
        if isx(ops[0]) and isx(ops[1]): E('%s.%s[0] = %s.%s[0];' % (X(ops[0]), q, X(ops[1]), q))
        elif isx(ops[0]): E('{ xmm_t t = {0}; t.%s[0] = LD%d(%s); %s = t; }' % (q, 64 if q == 'q' else 32, addr_expr(ins, ops[1]), X(ops[0])))
        else: E('ST%d(%s, %s.%s[0]);' % (64 if q == 'q' else 32, addr_expr(ins, ops[0]), X(ops[1]), q))
        return L
    if m in ('movd', 'movq'):
        bits = 32 if m == 'movd' else 64
        if isx(ops[0]) and isx(ops[1]): E('{ xmm_t t = {0}; t.q[0] = %s.q[0]; %s = t; }' % (X(ops[1]), X(ops[0])))
        elif isx(ops[0]): E('{ xmm_t t = {0}; t.q[0] = (uint64_t)%s; %s = t; }' % (rd(ins, ops[1], bits), X(ops[0])))
        else: E(wr(ins, ops[0], '%s.%s[0]' % (X(ops[1]), 'd' if bits == 32 else 'q'), bits))
        return L
    if m in ('movapd', 'movaps', 'movdqa', 'movdqu', 'movups', 'movupd'):
        if isx(ops[0]): E('%s = %s;' % (X(ops[0]), src_x(ins, ops[1])))
        else: E('STX(%s, %s);' % (addr_expr(ins, ops[0]), X(ops[1])))
        return L
    if m in ('movhpd', 'movhps'):
        if isx(ops[0]): E('%s.q[1] = LD64(%s);' % (X(ops[0]), addr_expr(ins, ops[1])))
        else: E('ST64(%s, %s.q[1]);' % (addr_expr(ins, ops[0]), X(ops[1])))
        return L
    if m in ('movlpd', 'movlps'):
        if isx(ops[0]): E('%s.q[0] = LD64(%s);' % (X(ops[0]), addr_expr(ins, ops[1])))
        else: E('ST64(%s, %s.q[0]);' % (addr_expr(ins, ops[0]), X(ops[1])))
        return L
    if m == 'movlhps': E('%s.q[1] = %s.q[0];' % (X(ops[0]), X(ops[1]))); return L
    sd = {'addsd': '+', 'subsd': '-', 'mulsd': '*', 'divsd': '/'}
    if m in sd: E('%s.f64[0] = %s.f64[0] %s %s;' % (X(ops[0]), X(ops[0]), sd[m], src_f64(ins, ops[1]))); return L
    ss = {'addss': '+', 'subss': '-', 'mulss': '*', 'divss': '/'}
    if m in ss: E('%s.f32[0] = %s.f32[0] %s %s;' % (X(ops[0]), X(ops[0]), ss[m], src_f32(ins, ops[1]))); return L
    if m in ('minsd', 'maxsd'):
        E('{ double a = %s.f64[0], b = %s; %s.f64[0] = (a %s b) ? a : b; }' % (X(ops[0]), src_f64(ins, ops[1]), X(ops[0]), '<' if m == 'minsd' else '>')); return L
    if m in ('minss', 'maxss'):
        E('{ float a = %s.f32[0], b = %s; %s.f32[0] = (a %s b) ? a : b; }' % (X(ops[0]), src_f32(ins, ops[1]), X(ops[0]), '<' if m == 'minss' else '>')); return L
    if m == 'sqrtsd': E('%s.f64[0] = sqrt(%s);' % (X(ops[0]), src_f64(ins, ops[1]))); return L
    if m == 'sqrtss': E('%s.f32[0] = sqrtf(%s);' % (X(ops[0]), src_f32(ins, ops[1]))); return L
    pk = {'addpd': ('f64', 2, '+'), 'addps': ('f32', 4, '+'), 'mulps': ('f32', 4, '*'), 'mulpd': ('f64', 2, '*'), 'subps': ('f32', 4, '-'), 'subpd': ('f64', 2, '-')}
    if m in pk:
        t, n, o = pk[m]
        E('{ xmm_t b = %s; for (int i = 0; i < %d; i++) %s.%s[i] %s= b.%s[i]; }' % (src_x(ins, ops[1]), n, X(ops[0]), t, o, t)); return L
    bw = {'xorpd': '^', 'xorps': '^', 'pxor': '^', 'andpd': '&', 'andps': '&', 'pand': '&', 'orpd': '|', 'orps': '|', 'por': '|'}
    if m in bw:
        if m in ('xorpd', 'xorps', 'pxor') and isx(ops[1]) and ops[0].reg == ops[1].reg:
            E('%s.q[0] = 0; %s.q[1] = 0;' % (X(ops[0]), X(ops[0]))); return L
        E('{ xmm_t b = %s; %s.q[0] %s= b.q[0]; %s.q[1] %s= b.q[1]; }' % (src_x(ins, ops[1]), X(ops[0]), bw[m], X(ops[0]), bw[m])); return L
    if m in ('andnpd', 'andnps', 'pandn'):
        E('{ xmm_t b = %s; %s.q[0] = ~%s.q[0] & b.q[0]; %s.q[1] = ~%s.q[1] & b.q[1]; }' % (src_x(ins, ops[1]), X(ops[0]), X(ops[0]), X(ops[0]), X(ops[0]))); return L
    if m in ('ucomisd', 'comisd', 'ucomiss', 'comiss'):
        if m.endswith('sd'): E('{ double a = %s.f64[0], b = %s;' % (X(ops[0]), src_f64(ins, ops[1])))
        else: E('{ float a = %s.f32[0], b = %s;' % (X(ops[0]), src_f32(ins, ops[1])))
        E('if (a != a || b != b) { zf = pf = cf = 1; } else { zf = a == b; pf = 0; cf = a < b; } of = 0; sf = 0; }')
        return L
    if m in ('cvtsi2sd', 'cvtsi2ss'):
        bits = ops[1].size * 8
        t = 'f64' if m.endswith('sd') else 'f32'
        ct = 'double' if t == 'f64' else 'float'
        E('%s.%s[0] = (%s)(%s)%s;' % (X(ops[0]), t, ct, S[bits], rd(ins, ops[1], bits))); return L
    if m in ('cvttsd2si', 'cvttss2si', 'cvtsd2si', 'cvtss2si'):
        src = src_f64(ins, ops[1]) if 'sd' in m else '(double)' + src_f32(ins, ops[1])
        if not m.startswith('cvtt'): src = 'nearbyint(%s)' % src
        E(wr(ins, ops[0], 'rt_cvtt%d(%s)' % (32 if ops[0].size == 4 else 64, src))); return L
    if m == 'cvtsd2ss': E('%s.f32[0] = (float)%s;' % (X(ops[0]), src_f64(ins, ops[1]))); return L
    if m == 'cvtss2sd': E('%s.f64[0] = (double)%s;' % (X(ops[0]), src_f32(ins, ops[1]))); return L
    if m == 'cvtpd2ps': E('{ xmm_t s = %s; xmm_t t = {0}; t.f32[0] = (float)s.f64[0]; t.f32[1] = (float)s.f64[1]; %s = t; }' % (src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'cvtps2pd':
        s = '%s' % X(ops[1]) if isx(ops[1]) else None
        if s: E('{ xmm_t s = %s; xmm_t t; t.f64[0] = s.f32[0]; t.f64[1] = s.f32[1]; %s = t; }' % (s, X(ops[0])))
        else: E('{ uint64_t a_ = %s; xmm_t s; s.q[0] = LD64(a_); xmm_t t; t.f64[0] = s.f32[0]; t.f64[1] = s.f32[1]; %s = t; }' % (addr_expr(ins, ops[1]), X(ops[0])))
        return L
    if m == 'cvttps2dq': E('{ xmm_t s = %s; for (int i = 0; i < 4; i++) %s.d[i] = rt_cvtt32(s.f32[i]); }' % (src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'unpcklps': E('{ xmm_t a = %s, b = %s, t; t.d[0] = a.d[0]; t.d[1] = b.d[0]; t.d[2] = a.d[1]; t.d[3] = b.d[1]; %s = t; }' % (X(ops[0]), src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'unpckhps': E('{ xmm_t a = %s, b = %s, t; t.d[0] = a.d[2]; t.d[1] = b.d[2]; t.d[2] = a.d[3]; t.d[3] = b.d[3]; %s = t; }' % (X(ops[0]), src_x(ins, ops[1]), X(ops[0]))); return L
    if m in ('unpcklpd', 'punpcklqdq'): E('{ xmm_t b = %s; %s.q[1] = b.q[0]; }' % (src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'shufps':
        imm = ops[2].imm
        E('{ xmm_t a = %s, b = %s, t; t.d[0] = a.d[%d]; t.d[1] = a.d[%d]; t.d[2] = b.d[%d]; t.d[3] = b.d[%d]; %s = t; }' % (
            X(ops[0]), src_x(ins, ops[1]), imm & 3, (imm >> 2) & 3, (imm >> 4) & 3, (imm >> 6) & 3, X(ops[0]))); return L
    if m == 'pshufd':
        imm = ops[2].imm
        E('{ xmm_t b = %s, t; t.d[0] = b.d[%d]; t.d[1] = b.d[%d]; t.d[2] = b.d[%d]; t.d[3] = b.d[%d]; %s = t; }' % (
            src_x(ins, ops[1]), imm & 3, (imm >> 2) & 3, (imm >> 4) & 3, (imm >> 6) & 3, X(ops[0]))); return L
    unp = {'punpcklbw': ('b', 8, 0), 'punpckhbw': ('b', 8, 8), 'punpcklwd': ('w', 4, 0), 'punpckhwd': ('w', 4, 4), 'punpckldq': ('d', 2, 0), 'punpckhdq': ('d', 2, 2)}
    if m in unp:
        t, n, o = unp[m]
        E('{ xmm_t a = %s, b = %s, r; for (int i = 0; i < %d; i++) { r.%s[2*i] = a.%s[%d+i]; r.%s[2*i+1] = b.%s[%d+i]; } %s = r; }' % (X(ops[0]), src_x(ins, ops[1]), n, t, t, o, t, t, o, X(ops[0]))); return L
    lane = {'paddd': ('d', 4, '+'), 'psubd': ('d', 4, '-'), 'paddw': ('w', 8, '+'), 'psubw': ('w', 8, '-'), 'paddb': ('b', 16, '+'), 'pmullw': ('w', 8, '*')}
    if m in lane:
        t, n, o = lane[m]
        E('{ xmm_t b = %s; for (int i = 0; i < %d; i++) %s.%s[i] = %s.%s[i] %s b.%s[i]; }' % (src_x(ins, ops[1]), n, X(ops[0]), t, X(ops[0]), t, o, t)); return L
    if m == 'pmulhw': E('{ xmm_t b = %s; for (int i = 0; i < 8; i++) %s.w[i] = (uint16_t)(((int32_t)%s.sw[i] * b.sw[i]) >> 16); }' % (src_x(ins, ops[1]), X(ops[0]), X(ops[0]))); return L
    if m == 'pmaddwd': E('{ xmm_t a = %s, b = %s, r; for (int i = 0; i < 4; i++) r.sd[i] = (int32_t)a.sw[2*i]*b.sw[2*i] + (int32_t)a.sw[2*i+1]*b.sw[2*i+1]; %s = r; }' % (X(ops[0]), src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'pcmpeqd': E('{ xmm_t b = %s; for (int i = 0; i < 4; i++) %s.d[i] = %s.d[i] == b.d[i] ? 0xffffffffu : 0; }' % (src_x(ins, ops[1]), X(ops[0]), X(ops[0]))); return L
    sh = {'psrad': ('sd', 4, '>>', 32), 'psraw': ('sw', 8, '>>', 16), 'psrlw': ('w', 8, '>>', 16), 'psllw': ('w', 8, '<<', 16), 'psrld': ('d', 4, '>>', 32), 'pslld': ('d', 4, '<<', 32)}
    if m in sh:
        t, n, o, b = sh[m]
        cnt = '%d' % ops[1].imm if ops[1].type == X86_OP_IMM else '(int)%s.q[0]' % X(ops[1])
        if t.startswith('s'):
            E('{ int k = %s; if (k > %d) k = %d; for (int i = 0; i < %d; i++) %s.%s[i] = %s.%s[i] >> k; }' % (cnt, b - 1, b - 1, n, X(ops[0]), t, X(ops[0]), t))
        else:
            E('{ int k = %s; for (int i = 0; i < %d; i++) %s.%s[i] = k >= %d ? 0 : %s.%s[i] %s k; }' % (cnt, n, X(ops[0]), t, b, X(ops[0]), t, o))
        return L
    if m in ('psrldq', 'pslldq'):
        k = ops[1].imm
        if m == 'psrldq': E('{ xmm_t s = %s, r = {0}; for (int i = 0; i + %d < 16; i++) r.b[i] = s.b[i + %d]; %s = r; }' % (X(ops[0]), k, k, X(ops[0])))
        else: E('{ xmm_t s = %s, r = {0}; for (int i = %d; i < 16; i++) r.b[i] = s.b[i - %d]; %s = r; }' % (X(ops[0]), k, k, X(ops[0])))
        return L
    if m == 'packssdw':
        E('{ xmm_t a = %s, b = %s, r; for (int i = 0; i < 4; i++) { int32_t v = a.sd[i]; r.sw[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; v = b.sd[i]; r.sw[4+i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; } %s = r; }' % (X(ops[0]), src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'packuswb':
        E('{ xmm_t a = %s, b = %s, r; for (int i = 0; i < 8; i++) { int v = a.sw[i]; r.b[i] = v > 255 ? 255 : v < 0 ? 0 : v; v = b.sw[i]; r.b[8+i] = v > 255 ? 255 : v < 0 ? 0 : v; } %s = r; }' % (X(ops[0]), src_x(ins, ops[1]), X(ops[0]))); return L
    if m == 'pinsrw': E('%s.w[%d] = (uint16_t)%s;' % (X(ops[0]), ops[2].imm & 7, rd(ins, ops[1], 16) if ops[1].type == X86_OP_MEM else '(uint16_t)' + REG64[REGMAP[regname(ops[1].reg)][0]])); return L
    cmps = {'cmpltsd': ('f64', '<', 'q', 'double'), 'cmpltss': ('f32', '<', 'd', 'float'), 'cmpnless': ('f32', 'NLE', 'd', 'float'), 'cmplesd': ('f64', '<=', 'q', 'double'), 'cmpeqsd': ('f64', '==', 'q', 'double')}
    if m in cmps:
        t, o, q, ct = cmps[m]
        src = src_f64(ins, ops[1]) if t == 'f64' else src_f32(ins, ops[1])
        cond = '!(a <= b)' if o == 'NLE' else 'a %s b' % o
        E('{ %s a = %s.%s[0], b = %s; %s.%s[0] = (%s) ? (%s)-1 : 0; }' % (ct, X(ops[0]), t, src, X(ops[0]), q, cond, 'uint64_t' if q == 'q' else 'uint32_t')); return L
    # ---------- x87 (mínimo)
    if m in ('fld', 'fstp', 'fst', 'fild', 'fistp', 'fprem', 'fnstsw', 'fucomi', 'fucomip', 'fxch', 'fldz', 'fld1', 'fchs', 'fabs', 'fadd', 'faddp', 'fmul', 'fmulp', 'fsub', 'fsubp', 'fdiv', 'fdivp', 'fdivrp', 'fsubrp', 'fucompi', 'fcomi', 'fcomip', 'fstsw'):
        return translate_x87(ins, m, ops, E, L, a)
    E('rt_unimpl(c, 0x%x, "%s");' % (a, ins.mnemonic + ' ' + ins.op_str)); unimpl[ins.mnemonic] += 1
    return L

def stn(op):
    n = regname(op.reg)  # st(0)..st(7)
    return int(n[3]) if n.startswith('st(') else int(n[2:]) if n.startswith('st') else 0

def translate_x87(ins, m, ops, E, L, a):
    ST = lambda i: 'c->st[(c->top + %d) & 7]' % i
    PUSH = lambda v: 'c->top = (c->top - 1) & 7; %s = %s;' % (ST(0), v)
    POP = 'c->top = (c->top + 1) & 7;'
    def memld(op):
        sz = op.size
        ad = addr_expr(ins, op)
        if sz == 4: return '(double)LDF32(%s)' % ad
        if sz == 8: return 'LDF64(%s)' % ad
        if sz == 10: return 'rt_ld80(%s)' % ad
    def memst(op, v):
        sz = op.size; ad = addr_expr(ins, op)
        if sz == 4: return 'STF32(%s, (float)(%s));' % (ad, v)
        if sz == 8: return 'STF64(%s, %s);' % (ad, v)
        if sz == 10: return 'rt_st80(%s, %s);' % (ad, v)
    if m == 'fld':
        E('{ double v = %s; %s }' % (memld(ops[0]) if ops[0].type == X86_OP_MEM else ST(stn(ops[0])), PUSH('v'))); return L
    if m == 'fild':
        bits = ops[0].size * 8
        E('{ double v = (double)(%s)LD%d(%s); %s }' % (S[bits], bits, addr_expr(ins, ops[0]), PUSH('v'))); return L
    if m == 'fldz': E(PUSH('0.0')); return L
    if m == 'fld1': E(PUSH('1.0')); return L
    if m in ('fstp', 'fst'):
        if ops[0].type == X86_OP_MEM: E(memst(ops[0], ST(0)))
        else: E('%s = %s;' % (ST(stn(ops[0])), ST(0)))
        if m == 'fstp': E(POP)
        return L
    if m == 'fistp':
        bits = ops[0].size * 8
        E('ST%d(%s, (%s)llrint(%s)); %s' % (bits, addr_expr(ins, ops[0]), S[bits], ST(0), POP)); return L
    if m == 'fxch':
        i = stn(ops[0]) if ops else 1
        E('{ double t = %s; %s = %s; %s = t; }' % (ST(0), ST(0), ST(i), ST(i))); return L
    if m == 'fprem':
        E('%s = fmod(%s, %s); c->fsw &= ~0x400;' % (ST(0), ST(0), ST(1))); return L
    if m in ('fnstsw', 'fstsw'):
        E('rax = (rax & ~0xffffull) | (uint16_t)(c->fsw | ((c->top & 7) << 11));'); return L
    if m in ('fucomi', 'fucomip', 'fucompi', 'fcomi', 'fcomip'):
        i = stn(ops[1]) if len(ops) > 1 else 1
        E('{ double a = %s, b = %s; if (a != a || b != b) { zf = pf = cf = 1; } else { zf = a == b; pf = 0; cf = a < b; } of = sf = 0; }' % (ST(0), ST(i)))
        if m.endswith('p') or m == 'fucompi': E(POP)
        return L
    if m == 'fchs': E('%s = -%s;' % (ST(0), ST(0))); return L
    if m == 'fabs': E('%s = fabs(%s);' % (ST(0), ST(0))); return L
    ar = {'fadd': '+', 'faddp': '+', 'fmul': '*', 'fmulp': '*', 'fsub': '-', 'fsubp': '-', 'fdiv': '/', 'fdivp': '/'}
    if m in ar:
        o = ar[m]
        if len(ops) == 1 and ops[0].type == X86_OP_MEM:
            E('%s = %s %s %s;' % (ST(0), ST(0), o, memld(ops[0])))
        else:
            d = stn(ops[0]) if ops else 1; s = stn(ops[1]) if len(ops) > 1 else 0
            E('%s = %s %s %s;' % (ST(d), ST(d), o, ST(s)))
            if m.endswith('p'): E(POP)
        return L
    if m in ('fdivrp', 'fsubrp'):
        d = stn(ops[0]) if ops else 1
        E('%s = %s %s %s; %s' % (ST(d), ST(0), '/' if m == 'fdivrp' else '-', ST(d), POP)); return L
    E('rt_unimpl(c, 0x%x, "%s");' % (a, ins.mnemonic)); unimpl[ins.mnemonic] += 1
    return L

# ---------------------------------------------------------------- generación por función
# funciones del juego sustituidas por código propio (rt/overrides.c)
OVERRIDES = {
    0x92cfa0: 'OV_has_app',              # SteamObject::has_app -> DLC siempre disponible
    0x92c110: 'OV_get_steam_language',   # idioma (sin Steam quedaba vacío = inglés)
    0x6172f0: 'OV_set_scale_type',       # modo de escalado elegido en el launcher
    0x616a60: 'OV_set_fullscreen',       # en Android siempre pantalla completa
    0x92c710: 'OV_unlock_achievement',   # SteamObject::unlock_achievement -> logros propios (rt/gameplay.c)
}
# funciones envueltas: el original se genera como F_<dir>_orig y F_<dir> llama al envoltorio,
# que puede llamar al original las veces que quiera (rt/gameplay.c)
WRAPS = {
    0x635490: 'WR_frame_update',         # Frame::update -> avance rápido, diálogos rápidos y trucos
    0x67d4e0: 'WR_player_hit',           # Frames::event_func_301: aplica el daño de las balas al jugador (invulnerable)
    0x611df0: 'WR_zlib_decode',          # stbi_zlib_decode_buffer: imágenes de Assets.dat -> zlib nativo (rt/perf.c)
    0x612720: 'WR_upload_texture',       # Image::upload_texture: solo se mide el tiempo (rt/perf.c)
    0x607c90: 'WR_upload_part',          # Image::upload_texture (parte que sube): subida diferida al dibujar (rt/perf.c)
    0x614000: 'WR_image_load',           # Image::load: colores de las skins (rt/skins.c)
    0x614870: 'WR_get_internal_image',   # get_internal_image: colores de las skins (rt/skins.c)
    0x5ae420: 'WR_create_creds',         # create_creds_358: cada línea de los créditos con sus propios valores (rt/gameplay.c)
}

def gen_function(entry):
    if entry in OVERRIDES:
        return '/* sustituida */\nvoid F_%x(Cpu *c) { %s(c); c->r[4] += 8; }' % (entry, OVERRIDES[entry])
    reg = region_of(entry)
    if reg is None:
        return None
    end = regions[reg]
    insns = [i for i in decode_region(reg) if i.address >= entry]
    if not insns or insns[0].address != entry:
        # entrada no alineada con la decodificación lineal: decodificar desde entry
        insns = []
        for ins in md.disasm(raw[entry - segs[0][0]: end - segs[0][0]], entry):
            insns.append(ins)
    addrs = set(i.address for i in insns)
    labels = set()
    for ins in insns:
        g = ins.groups
        if (CS_GRP_JUMP in g) and ins.operands and ins.operands[0].type == X86_OP_IMM:
            t = ins.operands[0].imm
            if t in addrs and t != entry: labels.add(t)
            elif t == entry: labels.add(t)
    for p in data_ptrs:
        if entry <= p < end and p in addrs: labels.add(p)
    # tablas de salto relativas (estilo PIC): todo destino posible es etiqueta
    if any(i.mnemonic in ('jmp', 'notrack jmp') and i.operands and i.operands[0].type != X86_OP_IMM for i in insns):
        for i in insns:
            if i.mnemonic == 'lea' and i.operands[1].type == X86_OP_MEM and i.operands[1].mem.base != 0 and regname(i.operands[1].mem.base) == 'rip':
                T = i.address + i.size + i.operands[1].mem.disp
                k = 0
                while k < 4096:
                    b = rd_mem(T + 4 * k, 4)
                    if b is None: break
                    t = (T + struct.unpack('<i', b)[0]) & 0xffffffffffffffff
                    if t in addrs: labels.add(t); k += 1
                    else: break
    lines = []
    name = names.get(entry, '')
    lines.append('/* %s */' % name.replace('*/', '* /'))
    lines.append('void F_%x%s(Cpu *c) {' % (entry, '_orig' if entry in WRAPS else ''))
    lines.append('uint64_t ' + ', '.join(REG64) + '; LOAD_();')
    lines.append('int cf = 0, zf = 0, sf = 0, of = 0, pf = 0; (void)cf; (void)zf; (void)sf; (void)of; (void)pf;')
    if entry in labels:
        lines.append('goto L_%x;' % entry)
    has_switch = False
    terminated = False
    for ins in insns:
        a = ins.address
        if a in labels:
            lines.append('L_%x:;' % a)
        terminated = False
        m = ins.mnemonic
        if m.startswith('bnd '): m = m[4:]
        if m in ('ret', 'repz ret', 'rep ret'):
            k = ins.operands[0].imm if ins.operands else 0
            lines.append('rsp += %d; %s return;' % (8 + k, SYNC)); terminated = True; continue
        if m in ('call',):
            op = ins.operands[0]
            ret = '0x%xull' % (a + ins.size)
            if op.type == X86_OP_IMM:
                t = op.imm
                if t in plt_names:
                    body = 'I_%s(c);' % sanitize(plt_names[t]); used_imports.add(plt_names[t])
                else:
                    need_entry(t); body = 'F_%x(c);' % t
            else:
                tv = rd(ins, op, 64)
                body = 'rt_call(c, %s);' % ('tgt' if True else tv)
                lines.append('{ uint64_t tgt = %s; rsp -= 8; ST64(rsp, %s); %s %s %s }' % (tv, ret, SYNC, body, LOAD))
                continue
            lines.append('rsp -= 8; ST64(rsp, %s); %s %s %s' % (ret, SYNC, body, LOAD))
            continue
        if m == 'jmp' or (m.startswith('j') and (m[1:] in CC or m[1:] in CCALIAS)) or m in ('jrcxz', 'jecxz'):
            op = ins.operands[0]
            cond = None
            if m == 'jrcxz': cond = 'rcx == 0'
            elif m == 'jecxz': cond = '(uint32_t)rcx == 0'
            elif m != 'jmp': cond = cc(m[1:])
            if op.type == X86_OP_IMM:
                t = op.imm
                if t in labels:
                    j = 'goto L_%x;' % t
                elif t in plt_names:
                    j = '{ rsp -= 0; %s I_%s(c); rsp = c->r[4]; %s rsp += 8; %s return; }' % (SYNC, sanitize(plt_names[t]), '', '')
                    # salto de cola a import: el import consume la dirección de retorno del llamador
                    j = '{ %s I_%s(c); return; }' % (SYNC, sanitize(plt_names[t])); used_imports.add(plt_names[t])
                else:
                    need_entry(t); j = '{ %s F_%x(c); return; }' % (SYNC, t)
                lines.append(('if (%s) %s' % (cond, j)) if cond else j)
                if not cond: terminated = True
            else:
                tv = rd(ins, op, 64)
                has_switch = True
                cases = ' '.join('case 0x%x: goto L_%x;' % (l, l) for l in sorted(labels))
                lines.append('{ uint64_t t = %s; switch (t) { %s default: %s rt_tailcall(c, t); return; } }' % (tv, cases, SYNC))
                terminated = True
            continue
        if m in ('hlt', 'ud2'):
            lines.append('rt_unimpl(c, 0x%x, "%s"); return;' % (a, m)); terminated = True; continue
        try:
            lines.extend(translate(None, ins))
        except Exception as ex:
            lines.append('rt_unimpl(c, 0x%x, "EXC %s");' % (a, (ins.mnemonic + ' ' + ins.op_str).replace('"', "'")))
            unimpl['EXC:' + ins.mnemonic + ':' + str(ex)[:40]] += 1
    if not terminated:
        last = insns[-1].address + insns[-1].size
        if last in sym_funcs or last in func_entries or region_of(last) is not None and last < TE:
            need_entry(last)
            lines.append('%s rt_tailcall(c, 0x%xull); return;' % (SYNC, last))
        else:
            lines.append('rt_unimpl(c, 0x%x, "fin de función"); return;' % last)
    lines.append('}')
    if entry in WRAPS:
        lines.append('/* envuelta */\nvoid F_%x(Cpu *c) { %s(c); }' % (entry, WRAPS[entry]))
    return '\n'.join(lines).replace('RETADDR', '0')

def sanitize(n): return n.replace('.', '_').replace('@', '_')
used_imports = set()

def X86OpFake(n): raise Exception('fake')

# ---- semilla de entradas
for s in starts: need_entry(s)
for p in sorted(data_ptrs):
    r = region_of(p)
    if r is not None and p not in func_entries and any(i.address == p for i in decode_region(r)):
        need_entry(p)  # puntero a código en datos: también entrada (vtables, callbacks)

out_funcs = {}
while pending:
    e = pending.pop()
    if e in out_funcs: continue
    if in_code(e) and region_of(e) is None:
        out_funcs[e] = None; continue
    if e in plt_names or not in_code(e):
        out_funcs[e] = None; continue
    out_funcs[e] = gen_function(e)

valid = sorted(e for e, v in out_funcs.items() if v)
print('funciones generadas:', len(valid))
print('no implementadas:', sum(unimpl.values()))
for k, v in unimpl.most_common(60): print('  ', v, k)

# escribir en trozos
NCH = int(os.environ.get('NCHUNKS', '64'))
hdr = '#include "../rt/rt.h"\n#include "decls.h"\n'
with open(os.path.join(OUT, 'decls.h'), 'w') as h:
    h.write('#pragma once\n#include "../rt/rt.h"\n')
    h.write('#define SYNC_() do { %s } while (0)\n' % SYNC_DEF)
    h.write('#define LOAD_() do { %s } while (0)\n' % LOAD_DEF)
    for e in valid: h.write('void F_%x(Cpu *c);\n' % e)
    for n in sorted(set(plt_names.values())): h.write('void I_%s(Cpu *c);\n' % sanitize(n))
    for n in OVERRIDES.values(): h.write('void %s(Cpu *c);\n' % n)
    for e, n in WRAPS.items(): h.write('void %s(Cpu *c);\nvoid F_%x_orig(Cpu *c);\n' % (n, e))
    h.write('void rt_tailcall(Cpu *c, uint64_t t);\n')
    h.write('double rt_ld80(uint64_t a); void rt_st80(uint64_t a, double v);\n')
per = (len(valid) + NCH - 1) // NCH
for ci in range(NCH):
    txt = hdr + ''.join(out_funcs[e] + '\n\n' for e in valid[ci * per:(ci + 1) * per])
    fn = os.path.join(OUT, 'funcs_%02d.c' % ci)
    if not os.path.exists(fn) or open(fn).read() != txt:
        open(fn, 'w').write(txt)
with open(os.path.join(OUT, 'table.c'), 'w') as t:
    t.write('#include "decls.h"\n')
    t.write('const uint64_t rt_fn_addr[] = {\n')
    for e in valid: t.write('0x%x,\n' % e)
    t.write('};\nconst gfn rt_fn_ptr[] = {\n')
    for e in valid: t.write('F_%x,\n' % e)
    t.write('};\nconst unsigned rt_fn_count = %d;\n' % len(valid))
    pl = sorted(plt_names.items())
    t.write('const uint64_t rt_plt_addr[] = {\n' + ''.join('0x%x,\n' % a for a, n in pl) + '};\n')
    t.write('const gfn rt_plt_ptr[] = {\n' + ''.join('I_%s,\n' % sanitize(n) for a, n in pl) + '};\n')
    t.write('const char *const rt_plt_name[] = {\n' + ''.join('"%s",\n' % n for a, n in pl) + '};\n')
    t.write('const unsigned rt_plt_count = %d;\n' % len(pl))
with open(os.path.join(OUT, 'imports.txt'), 'w') as fi:
    for n in sorted(set(plt_names.values())): fi.write(n + '\n')

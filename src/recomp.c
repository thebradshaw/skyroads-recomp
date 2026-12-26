// Translates the 16-bit x86 code in SKYROADS.EXE to C, the way a compiler reads a
// program: from the start, following every jump and call.
//
// Every call target becomes one C function named f_<offset>. Registers,
// flags and the stack are kept exactly as the original code expects them, so the
// translated functions can call each other freely. See docs/ARCHITECTURE.md.
#include "recomp.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

enum { MAX_FUNCS = 1000 };

static jmp_buf failed;
static char why[160];

static void fail(const char *format, ...) {
    va_list a;
    va_start(a, format);
    vsnprintf(why, sizeof why, format, a);
    va_end(a);
    longjmp(failed, 1);
}

// ---- Loading ----------------------------------------------------------------

// The program is one DOS .EXE with all its code in one segment, followed by its
// data. The few relocations are the number of the data segment.
GameImage game_image;
static u8 body[0x10000];                    // the code as it lies in memory
static u32 code_size;

static const u8 *file;
static u32 file_size;
static u16 get16(u32 at) {
    if (at + 2 > file_size) fail("the program is cut short");
    return file[at] | file[at + 1] << 8;
}

static void load(const u8 *exe, u32 size) {
    file = exe;
    file_size = size;
    if (get16(0) != 0x5A4D) fail("this is not a DOS program");
    u32 head = get16(8) * 16, table = get16(24), end = get16(4) * 512 - (get16(2) ? 512 - get16(2) : 0);
    if (end > size || head >= end || end - head > sizeof game_image.data) fail("the program has an unknown layout");
    memset(&game_image, 0, sizeof game_image);
    game_image.size = end - head;
    memcpy(game_image.data, exe + head, game_image.size);
    for (int i = 0, n = get16(6); i < n; i++) {
        u32 at = get16(table + 4 * i) + get16(table + 4 * i + 2) * 16;
        if (at + 2 > game_image.size) fail("a relocation is out of place");
        u16 v = (game_image.data[at] | game_image.data[at + 1] << 8) + LOAD_SEG;
        game_image.data[at] = (u8)v;
        game_image.data[at + 1] = v >> 8;
    }
    game_image.ss = get16(14) + LOAD_SEG;
    game_image.sp = get16(16);
    game_image.ip = get16(20);
    if (get16(22)) fail("the program starts in an unknown segment");
    memset(body, 0, sizeof body);
    code_size = game_image.size < sizeof body ? game_image.size : sizeof body;
    memcpy(body, game_image.data, code_size);
}

// ---- Decoding ---------------------------------------------------------------

enum { NONE, REG, SREG, MEM, IMM };         // kinds of operand
typedef struct { u8 kind, size, reg, seg, base, live; s16 disp; u16 from; u32 imm; } Operand;
// base: which of address_base. live: size of a constant that the program itself
// changes while it runs, or 0; it is read from memory at `from`.
typedef enum {
    BAD, ADD, OR, ADC, SBB, AND, SUB, XOR, CMP, TEST, MOV, PUSH, POP, LEA, LFAR, XCHG, INC, DEC, NEG, NOT,
    ROL, ROR, RCL, RCR, SHL, SHR, SAR, SHLD, SHRD, IMUL, MUL_A, IMUL_A, DIV_A, IDIV_A, MOVZX, MOVSX, BSWAP,
    CBW, CWD, ENTER, LEAVE, NOP, CLD, STD, CLC, STC, CMC, CLI, STI, PUSHA, POPA, PUSHF, POPF, SAHF,
    MOVS, STOS, LODS, SCAS, CMPS, OUTS, IN, OUT, INT, RET, RETF, IRET, HLT,
    CALL, CALL_FAR, CALL_FAR_MEM, CALL_MEM, JMP, JMP_FAR, JMP_MEM, JCC, JCXZ, LOOP, LOOPE, LOOPNE, UNKNOWN,
} Op;
typedef struct { u8 op, size, count, big, rep, cond; Operand o[3]; } Insn;

static const char *const reg8[] = {"al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"};
static const char *const reg16[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
static const char *const sregs[] = {"es", "cs", "ss", "ds", "fs", "gs"};
static const char *const address_base[] = {"R.bx+R.si", "R.bx+R.di", "R.bp+R.si", "R.bp+R.di", "R.si", "R.di", "R.bp", "R.bx", ""};
enum { DIRECT = 8, DS_ = 3, SS_ = 2 };

static const u8 *code;                      // the segment being read
static u16 at;
static u8 next8(void) { return code[at++]; }
static u16 next16(void) { u16 v = next8(); return v | next8() << 8; }
static u32 next32(void) { u32 v = next16(); return v | (u32)next16() << 16; }

static Operand reg_operand(int reg, int size) { return (Operand){.kind = REG, .size = size, .reg = reg}; }
static Operand imm_operand(u32 v, int size) { return (Operand){.kind = IMM, .size = size, .imm = v}; }
static Operand mem_operand(int base, int disp, int over, int size) {
    int seg = over >= 0 ? over : base == 2 || base == 3 || base == 6 ? SS_ : DS_;
    return (Operand){.kind = MEM, .size = size, .base = base, .disp = disp, .seg = seg};
}

static Operand modrm(u8 m, int size, int over) {
    int mod = m >> 6, rm = m & 7;
    if (mod == 3) return reg_operand(rm, size);
    if (mod == 0 && rm == 6) return mem_operand(DIRECT, next16(), over, size);
    return mem_operand(rm, mod == 1 ? (s8)next8() : mod == 2 ? next16() : 0, over, size);
}

static void set(Insn *i, Op op, int count, Operand a, Operand b, Operand c) {
    i->op = op;
    i->count = count;
    i->o[0] = a;
    i->o[1] = b;
    i->o[2] = c;
}

static Insn decode(u16 off) {
    static const Operand no;
    static const u8 shifts[8] = {ROL, ROR, RCL, RCR, SHL, SHR, UNKNOWN, SAR};
    Insn i = {0};
    int over = -1;
    code = body;
    at = off;
    for (;; at++) {
        u8 p = code[at];
        if (p == 0x66) i.big = 1;
        else if (p == 0xF3) i.rep = 1;
        else if (p == 0xF2) i.rep = 2;
        else if (p == 0x26 || p == 0x2E || p == 0x36 || p == 0x3E) over = p >> 3 & 3;
        else if (p == 0x64 || p == 0x65) over = p - 0x60;
        else break;
    }
    u8 b = next8(), m;
    int full = i.big ? 4 : 2, s = b & 1 ? full : 1;
#define IMM_FULL (i.big ? next32() : next16())
    if (b < 0x40 && (b & 7) < 6) {
        Op op = ADD + (b >> 3);
        if ((b & 7) >= 4) set(&i, op, 2, reg_operand(0, s), imm_operand(s == 1 ? next8() : IMM_FULL, s), no);
        else {
            m = next8();
            Operand rm = modrm(m, s, over), r = reg_operand(m >> 3 & 7, s);
            set(&i, op, 2, b & 2 ? r : rm, b & 2 ? rm : r, no);
        }
    } else if (b < 0x20 && (b & 7) >= 6 && b != 0x0F) {
        set(&i, b & 1 ? POP : PUSH, 1, (Operand){.kind = SREG, .size = 2, .reg = b >> 3}, no, no);
    } else if (b >= 0x40 && b < 0x60) {
        static const u8 ops[] = {INC, DEC, PUSH, POP};
        set(&i, ops[(b - 0x40) >> 3], 1, reg_operand(b & 7, full), no, no);
    } else if (b >= 0x70 && b < 0x80) {
        s8 d = next8();
        i.cond = b & 15;
        set(&i, JCC, 1, imm_operand((u16)(at + d), 2), no, no);
    } else if (b >= 0x91 && b < 0x98) set(&i, XCHG, 2, reg_operand(b & 7, full), reg_operand(0, full), no);
    else if (b >= 0xB0 && b < 0xC0) {
        s = b & 8 ? full : 1;
        set(&i, MOV, 2, reg_operand(b & 7, s), imm_operand(s == 1 ? next8() : IMM_FULL, s), no);
    } else switch (b) {
    case 0x60: set(&i, PUSHA, 0, no, no, no); break;
    case 0x61: set(&i, POPA, 0, no, no, no); break;
    case 0x68: set(&i, PUSH, 1, imm_operand(IMM_FULL, full), no, no); break;
    case 0x6A: set(&i, PUSH, 1, imm_operand((s8)next8(), full), no, no); break;
    case 0x69: case 0x6B: {
        m = next8();
        Operand rm = modrm(m, full, over);
        u32 v = b == 0x6B ? (u32)(s8)next8() : IMM_FULL;
        set(&i, IMUL, 3, reg_operand(m >> 3 & 7, full), rm, imm_operand(v, full));
        break;
    }
    case 0x6E: case 0x6F: set(&i, OUTS, 0, no, no, no); i.size = s; break;
    case 0x80: case 0x81: case 0x83: {
        m = next8();
        Operand rm = modrm(m, s, over);
        u32 v = b == 0x81 ? IMM_FULL : (u32)(s8)next8();
        set(&i, ADD + (m >> 3 & 7), 2, rm, imm_operand(v, s), no);
        break;
    }
    case 0x84: case 0x85: case 0x86: case 0x87: case 0x88: case 0x89: case 0x8A: case 0x8B: {
        m = next8();
        Operand rm = modrm(m, s, over), r = reg_operand(m >> 3 & 7, s);
        set(&i, b < 0x86 ? TEST : b < 0x88 ? XCHG : MOV, 2, b >= 0x8A ? r : rm, b >= 0x8A ? rm : r, no);
        break;
    }
    case 0x8C: case 0x8E: {
        m = next8();
        Operand rm = modrm(m, 2, over), r = {.kind = SREG, .size = 2, .reg = m >> 3 & 7};
        if (r.reg > 5) break;
        set(&i, MOV, 2, b == 0x8E ? r : rm, b == 0x8E ? rm : r, no);
        break;
    }
    case 0x8D: case 0xC4: case 0xC5: {
        m = next8();
        if (m >= 0xC0) break;
        set(&i, b == 0x8D ? LEA : LFAR, 2, reg_operand(m >> 3 & 7, full), modrm(m, full, over), no);
        i.cond = b == 0xC4 ? 0 : 3;         // the segment register it loads
        break;
    }
    case 0x8F: m = next8(); set(&i, POP, 1, modrm(m, full, over), no, no); break;
    case 0x90: set(&i, NOP, 0, no, no, no); break;
    case 0x98: set(&i, CBW, 0, no, no, no); break;
    case 0x99: set(&i, CWD, 0, no, no, no); break;
    case 0x9A: set(&i, CALL_FAR, 1, imm_operand(next32(), 4), no, no); break;
    case 0x9C: set(&i, PUSHF, 0, no, no, no); break;
    case 0x9D: set(&i, POPF, 0, no, no, no); break;
    case 0x9E: set(&i, SAHF, 0, no, no, no); break;
    case 0xA0: case 0xA1: set(&i, MOV, 2, reg_operand(0, s), mem_operand(DIRECT, next16(), over, s), no); break;
    case 0xA2: case 0xA3: set(&i, MOV, 2, mem_operand(DIRECT, next16(), over, s), reg_operand(0, s), no); break;
    case 0xA8: case 0xA9: set(&i, TEST, 2, reg_operand(0, s), imm_operand(s == 1 ? next8() : IMM_FULL, s), no); break;
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF: {
        static const u8 ops[] = {MOVS, CMPS, 0, STOS, LODS, SCAS};
        set(&i, ops[(b - 0xA4) >> 1], 0, mem_operand(4, 0, over, s), no, no);
        i.size = s;
        break;
    }
    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        m = next8();
        Operand rm = modrm(m, s, over);
        set(&i, shifts[m >> 3 & 7], 2, rm, b < 0xD0 ? imm_operand(next8(), 1) : b < 0xD2 ? imm_operand(1, 1) : reg_operand(1, 1), no);
        break;
    }
    case 0xC2: case 0xCA: set(&i, b == 0xC2 ? RET : RETF, 1, imm_operand(next16(), 2), no, no); break;
    case 0xC3: case 0xCB: set(&i, b == 0xC3 ? RET : RETF, 0, no, no, no); break;
    case 0xC6: case 0xC7: {
        m = next8();
        Operand rm = modrm(m, s, over);
        set(&i, MOV, 2, rm, imm_operand(s == 1 ? next8() : IMM_FULL, s), no);
        break;
    }
    case 0xC8: { u32 n = next16(); set(&i, ENTER, 2, imm_operand(n, 2), imm_operand(next8(), 1), no); break; }
    case 0xC9: set(&i, LEAVE, 0, no, no, no); break;
    case 0xCD: set(&i, INT, 1, imm_operand(next8(), 1), no, no); break;
    case 0xCF: set(&i, IRET, 0, no, no, no); break;
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: {
        static const u8 ops[] = {LOOPNE, LOOPE, LOOP, JCXZ};
        s8 d = next8();
        set(&i, ops[b & 3], 1, imm_operand((u16)(at + d), 2), no, no);
        break;
    }
    case 0xE4: case 0xE5: set(&i, IN, 2, reg_operand(0, s), imm_operand(next8(), 1), no); break;
    case 0xE6: case 0xE7: set(&i, OUT, 2, imm_operand(next8(), 1), reg_operand(0, s), no); break;
    case 0xEC: case 0xED: set(&i, IN, 2, reg_operand(0, s), reg_operand(2, 2), no); break;
    case 0xEE: case 0xEF: set(&i, OUT, 2, reg_operand(2, 2), reg_operand(0, s), no); break;
    case 0xE8: case 0xE9: { u16 d = next16(); set(&i, b == 0xE8 ? CALL : JMP, 1, imm_operand((u16)(at + d), 2), no, no); break; }
    case 0xEA: set(&i, JMP_FAR, 1, imm_operand(next32(), 4), no, no); break;
    case 0xEB: { s8 d = next8(); set(&i, JMP, 1, imm_operand((u16)(at + d), 2), no, no); break; }
    case 0xF4: set(&i, HLT, 0, no, no, no); break;
    case 0xF5: set(&i, CMC, 0, no, no, no); break;
    case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD: {
        static const u8 ops[] = {CLC, STC, CLI, STI, CLD, STD};
        set(&i, ops[b - 0xF8], 0, no, no, no);
        break;
    }
    case 0xF6: case 0xF7: {
        static const u8 ops[] = {TEST, UNKNOWN, NOT, NEG, MUL_A, IMUL_A, DIV_A, IDIV_A};
        m = next8();
        Operand rm = modrm(m, s, over);
        int k = m >> 3 & 7;
        set(&i, ops[k], k ? 1 : 2, rm, k ? no : imm_operand(s == 1 ? next8() : IMM_FULL, s), no);
        break;
    }
    case 0xFE: case 0xFF: {
        static const u8 ops[] = {INC, DEC, CALL_MEM, CALL_FAR_MEM, JMP_MEM, JMP_MEM, PUSH, UNKNOWN};
        m = next8();
        int k = m >> 3 & 7;
        set(&i, b == 0xFE && k > 1 ? UNKNOWN : ops[k], 1, modrm(m, s, over), no, no);
        break;
    }
    case 0x0F:
        b = next8();
        if (b >= 0x80 && b < 0x90) {
            u16 d = next16();
            i.cond = b & 15;
            set(&i, JCC, 1, imm_operand((u16)(at + d), 2), no, no);
        } else if (b >= 0xC8 && b < 0xD0) set(&i, BSWAP, 1, reg_operand(b & 7, 4), no, no);
        else if (b == 0xB2 || b == 0xB4 || b == 0xB5) {
            m = next8();
            set(&i, LFAR, 2, reg_operand(m >> 3 & 7, full), modrm(m, full, over), no);
            i.cond = b & 7;                 // ss, fs, gs
        } else if (b == 0xB6 || b == 0xB7 || b == 0xBE || b == 0xBF) {
            m = next8();
            set(&i, b < 0xB8 ? MOVZX : MOVSX, 2, reg_operand(m >> 3 & 7, full), modrm(m, b & 1 ? 2 : 1, over), no);
        } else if (b == 0xA4 || b == 0xA5 || b == 0xAC || b == 0xAD) {
            m = next8();
            Operand rm = modrm(m, full, over);
            set(&i, b < 0xA8 ? SHLD : SHRD, 3, rm, reg_operand(m >> 3 & 7, full), b & 1 ? reg_operand(1, 1) : imm_operand(next8(), 1));
        } else if (b == 0xAF) {
            m = next8();
            set(&i, IMUL, 2, reg_operand(m >> 3 & 7, full), modrm(m, full, over), no);
        } else set(&i, UNKNOWN, 0, no, no, no);
        break;
    default: break;
    }
    if (!i.size && i.op) i.size = i.o[0].size;
    for (int k = 0; k < changed_constant_count; k++) {      // they all end their instruction
        u16 from = changed_constants[k];
        if (from <= off || from >= at) continue;
        for (int n = 0; n < i.count; n++) if (i.o[n].kind == IMM) { i.o[n].from = from; i.o[n].live = at - from; }
    }
    return i;
}

// ---- Finding the code -------------------------------------------------------

static struct { Insn i; u8 known; u16 next; } *seen;        // decoded once
typedef struct { u16 off; u32 first, count; } Func;         // count instructions, listed in offsets
static Func funcs[MAX_FUNCS];
static int func_count;
static u8 is_func[0x10000];
static u16 *offsets;                        // of every function's instructions, sorted
static u32 offset_count, offset_room;
static u8 here[0x10000];                    // instructions of the function at hand

static Insn *insn(u16 off) {
    if (!seen[off].known) {
        seen[off].i = decode(off);
        seen[off].next = at;
        seen[off].known = 1;
    }
    return &seen[off].i;
}

static void add_func(u16 off) {
    if (off >= code_size) fail("a call leaves the program");
    if (is_func[off]) return;
    is_func[off] = 1;
    if (func_count == MAX_FUNCS) fail("the program has too many functions");
    funcs[func_count++].off = off;
}

static int by_value(const void *a, const void *b) { return *(const u16 *)a - *(const u16 *)b; }

// Finds every instruction reachable from a function's start without following calls.
static void trace(int f) {
    static u16 work[0x10000];
    int n = 0;
    u32 first = offset_count;
    memset(here, 0, sizeof here);
    work[n++] = funcs[f].off;
    while (n) {
        u16 off = work[--n];
        while (!here[off]) {
            here[off] = 1;
            if (offset_count == offset_room) {
                offset_room = offset_room ? offset_room * 2 : 65536;
                offsets = realloc(offsets, offset_room * sizeof *offsets);
                if (!offsets) fail("out of memory");
            }
            offsets[offset_count++] = off;
            const Insn *i = insn(off);
            u16 next = seen[off].next, to = i->o[0].imm;
            if (n > 0xFFF0) fail("a function is too large");
            if (i->op == BAD) break;
            if (i->op == CALL) add_func(to);
            else if (i->op == JCC || (i->op >= JCXZ && i->op <= LOOPNE)) work[n++] = to;
            else if (i->op == JMP) { work[n++] = to; break; }
            else if (i->op == JMP_MEM || i->op == JMP_FAR || (i->op >= RET && i->op <= HLT)) break;
            off = next;
        }
    }
    funcs[f].first = first;
    funcs[f].count = offset_count - first;
    qsort(offsets + first, offset_count - first, sizeof *offsets, by_value);
}

static int by_place(const void *a, const void *b) {
    return ((const Func *)a)->off - ((const Func *)b)->off;
}

// ---- Writing ----------------------------------------------------------------

static char *text;
static u32 length, room;

static void out(const char *format, ...) {
    va_list a;
    for (;;) {
        va_start(a, format);
        int n = vsnprintf(text + length, room - length, format, a);
        va_end(a);
        if (length + n < room) { length += n; return; }
        room = room ? room * 2 : 1 << 21;
        char *more = realloc(text, room);
        if (!more) fail("out of memory");
        text = more;
    }
}

// Operands as text. Each call uses the next of a few buffers.
static char *buffer(void) {
    static char ring[16][160];
    static int n;
    return ring[n = (n + 1) & 15];
}
#define TEXT(...) ({ char *t_ = buffer(); snprintf(t_, 160, __VA_ARGS__); t_; })

static const char *seg_base(int s) { return s == 1 ? "LOAD_BASE" : TEXT("S_%s.base", sregs[s]); }
static const char *address(const Operand *o) {
    int d = (u16)o->disp;
    if (o->base == DIRECT) return TEXT("(u16)(0x%x)", d);
    return d ? TEXT("(u16)(%s+0x%x)", address_base[o->base], d) : TEXT("(u16)(%s)", address_base[o->base]);
}
static const char *reg_name(const Operand *o) {
    return o->size == 1 ? TEXT("R.%s", reg8[o->reg]) : TEXT(o->size == 4 ? "R.e%s" : "R.%s", reg16[o->reg]);
}
static const char *get_as(const Operand *o, int size) {
    switch (o->kind) {
    case REG: return reg_name(o);
    case SREG: return o->reg == 1 ? "LOAD_SEG" : TEXT("S_%s.sel", sregs[o->reg]);
    case IMM:
        if (o->live) return size > 1 && o->live == 1 ? TEXT("(u%d)(s8)r8(LOAD_BASE,0x%x)", size * 8, o->from) : TEXT("r%d(LOAD_BASE,0x%x)", size * 8, o->from);
        return TEXT("0x%xu", size == 1 ? o->imm & 0xFF : size == 2 ? o->imm & 0xFFFF : o->imm);
    }
    return TEXT("r%d(%s,%s)", size * 8, seg_base(o->seg), address(o));
}
static const char *get(const Operand *o) { return get_as(o, o->size); }
static void put(const Operand *o, const char *v) {
    if (o->kind == REG) out("%s=%s;", reg_name(o), v);
    else if (o->kind == SREG) out("setseg(&S_%s,%s);", sregs[o->reg], v);
    else out("w%d(%s,%s,%s);", o->size * 8, seg_base(o->seg), address(o), v);
}

// 1 unless the flags set by an instruction are certainly overwritten before use.
static int flags_live(u16 off) {
    for (int k = 0; k < 12; k++) {
        off = seen[off].next;
        if (!here[off]) return 1;
        const Insn *i = insn(off);
        switch (i->op) {
        case ADD: case SUB: case CMP: case AND: case OR: case XOR: case TEST: case NEG: return 0;
        case MOV: case PUSH: case POP: case LEA: case LFAR: case NOP: case XCHG: case CBW: case CWD: case LEAVE: case ENTER:
        case PUSHA: case POPA: case NOT: case CLD: case STD: case IN: case OUT: case BSWAP: case MOVZX: case MOVSX: case CLI: case STI: break;
        case LODS: case STOS: case MOVS: if (i->rep) return 1; break;
        default: return 1;
        }
    }
    return 1;
}

static void after_call(u16 next) { out("if(R_ip!=0x%x)redirect(0x%x);", next, next); }

static void one(u16 off, const Insn *i, u16 next) {
    static const char *const names[] = {[ADD] = "add", "or", "adc", "sbb", "and", "sub", "xor", "sub", "and", [INC] = "inc", "dec", "neg",
        [ROL] = "rol", "ror", "rcl", "rcr", "shl", "shr", "sar", "shld", "shrd", "imul", "mul", "imul", "div", "idiv"};
    static const char *const conditions[] = {"of", "!of", "cf", "!cf", "!zr", "zr", "(cf||!zr)", "(!cf&&zr)", "SF", "!SF", NULL, NULL,
        "(SF!=of)", "(SF==of)", "(!zr||SF!=of)", "(zr&&SF==of)"};
    const Operand *a = &i->o[0], *b = &i->o[1];
    int n = a->size * 8;
    switch (i->op) {
    case JCC: case JMP: case JCXZ: case LOOP: case LOOPE: case LOOPNE: {
        const char *cond = i->op == JCC ? conditions[i->cond] : i->op == JCXZ ? "R.cx==0" : i->op == LOOP ? "--R.cx" : i->op == LOOPE ? "--R.cx&&!zr" : "--R.cx&&zr";
        u16 to = a->imm;
        if (!cond) break;                   // tests parity, which is not kept
        if (i->op != JMP) out("if(%s)", cond);
        if (to <= off) out("{POLL(0x%x);", off);
        out(to <= off ? "goto L%04x;}" : "goto L%04x;", to);
        return;
    }
    case MOV: put(a, get(b)); return;
    case PUSH:
        if (a->kind == IMM && !a->live) out(i->big ? "push32(0x%xu);" : "push16(0x%x);", i->big ? a->imm : a->imm & 0xFFFF);
        else out("push%d(%s);", a->size == 4 ? 32 : 16, get(a));
        return;
    case POP: out("{u%d t=pop%d();", n, n); put(a, "t"); out("}"); return;
    case LEA: put(a, address(b)); return;
    case LFAR:
        out("{u16 a=%s;u32 b=%s;u16 v=r16(b,a),s=r16(b,(u16)(a+2));", address(b), seg_base(b->seg));
        put(a, "v");
        out(" setseg(&S_%s,s);}", sregs[i->cond]);
        return;
    case ADD: case SUB: case ADC: case SBB: case AND: case OR: case XOR: case CMP: case TEST: {
        const char *x = get(a), *y = get_as(b, a->size);
        static const char sign[] = {[ADD] = '+', [SUB] = '-', [AND] = '&', [OR] = '|', [XOR] = '^'};
        if (i->op == XOR && !strcmp(x, y)) { put(a, "0"); out("cf=of=0;zr=0;sg=0;"); }
        else if (i->op == CMP || i->op == TEST) out("%s%d(%s,%s);", names[i->op], n, x, y);
        else if (i->op != ADC && i->op != SBB && !flags_live(off)) put(a, TEXT("(u%d)(%s%c%s)", n, x, sign[i->op], y));
        else put(a, TEXT("%s%d(%s,%s)", names[i->op], n, x, y));
        return;
    }
    case INC: case DEC: case NEG: put(a, TEXT("%s%d(%s)", names[i->op], n, get(a))); return;
    case NOT: put(a, TEXT("(u%d)~%s", n, get(a))); return;
    case SHL: case SHR: case SAR: case ROL: case ROR: case RCL: case RCR: put(a, TEXT("%s%d(%s,%s)", names[i->op], n, get(a), get(b))); return;
    case SHLD: case SHRD: put(a, TEXT("%s%d(%s,%s,%s)", names[i->op], n, get(a), get(b), get(&i->o[2]))); return;
    case IMUL: {
        const Operand *x = i->count == 3 ? b : a, *y = i->count == 3 ? &i->o[2] : b;
        put(a, TEXT("imul%d(%s,%s)", n, get(x), get_as(y, a->size)));
        return;
    }
    case MUL_A: case IMUL_A: case DIV_A: case IDIV_A: out("%s_a%d(%s);", names[i->op], n, get(a)); return;
    case XCHG: out("{u%d t=%s;", n, get(a)); put(a, get(b)); put(b, "t"); out("}"); return;
    case MOVZX: case MOVSX: put(a, TEXT("(u%d)(%c%d)%s", n, i->op == MOVZX ? 'u' : 's', b->size * 8, get(b))); return;
    case BSWAP: put(a, TEXT("swap32(%s)", get(a))); return;
    case CBW: out(i->big ? "R.eax=(s16)R.ax;" : "R.ax=(s8)R.al;"); return;
    case CWD: out(i->big ? "R.edx=(s32)R.eax>>31;" : "R.dx=(s16)R.ax>>15;"); return;
    case ENTER: if (b->imm) break; out("push16(R.bp);R.bp=R.sp;R.sp-=0x%x;", a->imm); return;
    case LEAVE: out("R.sp=R.bp;R.bp=pop16();"); return;
    case NOP: case CLI: case STI: return;
    case CLD: out("df=0;"); return;
    case STD: out("df=1;"); return;
    case CLC: out("cf=0;"); return;
    case STC: out("cf=1;"); return;
    case CMC: out("cf=!cf;"); return;
    case PUSHA: out(i->big ? "pusha32();" : "pusha16();"); return;
    case POPA: out(i->big ? "popa32();" : "popa16();"); return;
    case PUSHF: out("push16(getflags());"); return;
    case POPF: out("setflags(pop16());"); return;
    case SAHF: out("setflags(R.ah);"); return;
    case MOVS: case LODS: case CMPS: out("%s%d(%s,%d);", i->op == MOVS ? "movs" : i->op == LODS ? "lods" : "cmps", i->size * 8, seg_base(a->seg), i->rep); return;
    case STOS: case SCAS: case OUTS: out("%s%d(%d);", i->op == STOS ? "stos" : i->op == SCAS ? "scas" : "outs", i->size * 8, i->rep); return;
    case IN: put(a, TEXT("port_in%d(%s)", n, get(b))); return;
    case OUT: out("port_out%d(%s,%s);", b->size * 8, get(a), get(b)); return;
    case INT: out("host_int(0x%x);", a->imm); return;
    case RET: out("R_ip=pop16();R.sp+=%d;return;", i->count ? a->imm : 0); return;
    case RETF: out("R_ip=pop16();R_cs=pop16();R.sp+=%d;return;", i->count ? a->imm : 0); return;
    case IRET: out("R_ip=pop16();R_cs=pop16();setflags(pop16());return;"); return;
    case CALL: out("push16(0x%x);f_%04x();", next, a->imm); after_call(next); return;
    case CALL_MEM: out("{u16 o=%s;push16(0x%x);dispatch(o);}", get(a), next); after_call(next); return;
    // The interrupt handlers end by jumping to the handler that was there before.
    // Here that is the end of the interrupt.
    case JMP_FAR: out("R_ip=pop16();R_cs=pop16();setflags(pop16());return;"); return;
    }
    out("bad_code(0x%x);return;", off);
}

static void emit(int f, u8 *patched) {
    const u16 *order = offsets + funcs[f].first;
    int n = funcs[f].count;
    memset(here, 0, sizeof here);
    for (int k = 0; k < n; k++) here[order[k]] = 1;
    out("void f_%04x(void){\n", funcs[f].off);
    if (order[0] != funcs[f].off) out("goto L%04x;\n", funcs[f].off);
    for (int k = 0; k < n; k++) {
        u16 off = order[k], next = seen[off].next;
        const Insn *i = insn(off);
        out("L%04x:;\n", off);
        for (int p = 0; p < patch_count; p++)
            if (patches[p].off == off) { patched[p] = 1; out("%s\n", patches[p].code); }
        if (i->op == BAD) { out("bad_code(0x%x);return;\n", off); continue; }
        one(off, i, next);
        if (here[next] && (k + 1 == n || order[k + 1] != next)) out("goto L%04x;", next);
        out("\n");
    }
    out("}\n");
}

char *recomp_translate(const u8 *exe, u32 size, char *error, int error_size) {
    u8 *patched = NULL;
    text = NULL;
    length = room = func_count = offset_count = 0;
    memset(is_func, 0, sizeof is_func);
    if (setjmp(failed)) {
        snprintf(error, error_size, "%s.", why);
        free(text);
        text = NULL;
    } else {
        seen = calloc(0x10000, sizeof *seen);
        patched = calloc(patch_count, 1);
        if (!seen || !patched) fail("out of memory");
        load(exe, size);
        add_func(game_image.ip);
        for (int i = 0; i < extra_entry_count; i++) add_func(extra_entries[i]);
        for (int f = 0; f < func_count; f++) trace(f);
        qsort(funcs, func_count, sizeof *funcs, by_place);
        for (int f = 0; f < func_count; f++) out("void f_%04x(void);\n", funcs[f].off);
        for (int f = 0; f < func_count; f++) emit(f, patched);
        for (int p = 0; p < patch_count; p++) if (!patched[p]) fail("nothing to patch at %04X", patches[p].off);
        out("const GameFunc game_funcs[]={\n");
        for (int f = 0; f < func_count; f++) out("{0x%x,f_%04x},\n", funcs[f].off, funcs[f].off);
        out("};\nconst int game_func_count=%d;\n", func_count);
    }
    free(seen);
    free(patched);
    free(offsets);
    seen = NULL;
    offsets = NULL;
    offset_room = 0;
    return text;
}

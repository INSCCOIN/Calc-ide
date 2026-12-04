/* cpu.c - an 8086 with the 80186 additions (PUSHA, ENTER, BOUND,
 * IMUL imm, shifts by imm, INS/OUTS, PUSH imm), interpreted.
 *
 * Guest memory goes through mem.c; I/O through port_in/port_out; the BIOS
 * is reached by the private opcode 0F FF nn that only the BIOS's own stubs
 * at F000 use (0F is an invalid opcode on the 80186, so nothing else has it).
 */
#include "mcmd.h"
#if MCMD_ENABLED
#include <string.h>

Cpu cpu;

static int seg_ovr;          /* -1 none, else ES/CS/SS/DS */
static int rep;              /* 0, 0xF2, 0xF3 */
static uint16_t ins_ip;      /* start of the instruction, prefixes included */

#define LIN(s, o) ((((uint32_t)(s) << 4) + (uint16_t)(o)) & 0xFFFFF)

static inline uint8_t rb(int s, uint16_t o) { return gmem_rb(LIN(cpu.s[s], o)); }
static inline void wb(int s, uint16_t o, uint8_t v) { gmem_wb(LIN(cpu.s[s], o), v); }
static inline uint16_t rw(int s, uint16_t o)
{
    if (o == 0xFFFF) return (uint16_t)(rb(s, o) | rb(s, 0) << 8);
    return gmem_rw(LIN(cpu.s[s], o));
}
static inline void ww(int s, uint16_t o, uint16_t v)
{
    if (o == 0xFFFF) { wb(s, o, (uint8_t)v); wb(s, 0, (uint8_t)(v >> 8)); return; }
    gmem_ww(LIN(cpu.s[s], o), v);
}

static inline uint8_t fetch8(void) { uint8_t v = rb(CS, cpu.ip); cpu.ip++; return v; }
static inline uint16_t fetch16(void) { uint16_t v = rw(CS, cpu.ip); cpu.ip += 2; return v; }

void cpu_push(uint16_t v) { cpu.r[SP] -= 2; ww(SS, cpu.r[SP], v); }
uint16_t cpu_pop(void) { uint16_t v = rw(SS, cpu.r[SP]); cpu.r[SP] += 2; return v; }

static inline uint8_t get8(int i) { return i < 4 ? (uint8_t)cpu.r[i] : (uint8_t)(cpu.r[i - 4] >> 8); }
static inline void set8(int i, uint8_t v) { if (i < 4) SETLO(i, v); else SETHI(i - 4, v); }

/* ---- flags ---- */
static const uint8_t parity[256] = {
#define P2(n) n, n ^ 1, n ^ 1, n
#define P4(n) P2(n), P2(n ^ 1), P2(n ^ 1), P2(n)
#define P6(n) P4(n), P4(n ^ 1), P4(n ^ 1), P4(n)
    P6(1), P6(0), P6(0), P6(1)
};

static inline void setf(uint16_t f, int on) { if (on) cpu.flags |= f; else cpu.flags &= (uint16_t)~f; }

static void szp8(uint8_t v) { setf(F_ZF, v == 0); setf(F_SF, v & 0x80); setf(F_PF, parity[v]); }
static void szp16(uint16_t v) { setf(F_ZF, v == 0); setf(F_SF, v & 0x8000); setf(F_PF, parity[v & 0xFF]); }

static uint32_t alu(int op, uint32_t a, uint32_t b, int w)
{
    uint32_t r = 0, msb = w ? 0x8000 : 0x80, mask = w ? 0xFFFF : 0xFF;
    int c = cpu.flags & F_CF;
    switch (op) {
    case 0: case 2:                          /* ADD, ADC */
        r = a + b + (op == 2 ? c : 0);
        setf(F_CF, r > mask);
        setf(F_AF, (a ^ b ^ r) & 0x10);
        setf(F_OF, (r ^ a) & (r ^ b) & msb);
        break;
    case 5: case 3: case 7:                  /* SUB, SBB, CMP */
        r = a - b - (op == 3 ? c : 0);
        setf(F_CF, (a & mask) < (b & mask) + (uint32_t)(op == 3 ? c : 0));
        setf(F_AF, (a ^ b ^ r) & 0x10);
        setf(F_OF, (a ^ b) & (a ^ r) & msb);
        break;
    case 1: r = a | b; goto logic;
    case 4: r = a & b; goto logic;
    case 6: r = a ^ b;
    logic:
        cpu.flags &= (uint16_t)~(F_CF | F_OF | F_AF);
        break;
    }
    r &= mask;
    if (w) szp16((uint16_t)r); else szp8((uint8_t)r);
    return r;
}

/* ---- ModRM ---- */
static int mod, reg, rm;
static uint16_t ea_off;
static int ea_seg;

static void modrm(void)
{
    uint8_t m = fetch8();
    int defseg = DS;
    mod = m >> 6; reg = (m >> 3) & 7; rm = m & 7;
    if (mod == 3) return;
    switch (rm) {
    case 0: ea_off = (uint16_t)(cpu.r[BX] + cpu.r[SI]); break;
    case 1: ea_off = (uint16_t)(cpu.r[BX] + cpu.r[DI]); break;
    case 2: ea_off = (uint16_t)(cpu.r[BP] + cpu.r[SI]); defseg = SS; break;
    case 3: ea_off = (uint16_t)(cpu.r[BP] + cpu.r[DI]); defseg = SS; break;
    case 4: ea_off = cpu.r[SI]; break;
    case 5: ea_off = cpu.r[DI]; break;
    case 6:
        if (mod == 0) { ea_off = fetch16(); break; }
        ea_off = cpu.r[BP]; defseg = SS; break;
    case 7: ea_off = cpu.r[BX]; break;
    }
    if (mod == 1) ea_off = (uint16_t)(ea_off + (int8_t)fetch8());
    else if (mod == 2) ea_off = (uint16_t)(ea_off + fetch16());
    ea_seg = seg_ovr >= 0 ? seg_ovr : defseg;
}

static uint8_t rm8(void) { return mod == 3 ? get8(rm) : rb(ea_seg, ea_off); }
static uint16_t rm16(void) { return mod == 3 ? cpu.r[rm] : rw(ea_seg, ea_off); }
static void wrm8(uint8_t v) { if (mod == 3) set8(rm, v); else wb(ea_seg, ea_off, v); }
static void wrm16(uint16_t v) { if (mod == 3) cpu.r[rm] = v; else ww(ea_seg, ea_off, v); }

/* ---- interrupts ---- */
void cpu_irq(int vec)
{
    cpu_push((uint16_t)(cpu.flags | 0xF000));
    cpu_push(cpu.s[CS]);
    cpu_push(cpu.ip);
    cpu.flags &= (uint16_t)~(F_IF | F_TF);
    cpu.ip = gmem_rw((uint32_t)vec * 4);
    cpu.s[CS] = gmem_rw((uint32_t)vec * 4 + 2);
    cpu.halted = 0;
}

void cpu_reset(void)
{
    memset(&cpu, 0, sizeof cpu);
    cpu.s[CS] = 0xF000;
    cpu.ip = 0xFFF0;
    cpu.flags = 0xF002;
}

/* ---- shifts and rotates ---- */
static uint32_t shift(int op, uint32_t v, int cnt, int w)
{
    uint32_t msb = w ? 0x8000 : 0x80, mask = w ? 0xFFFF : 0xFF;
    int bits = w ? 16 : 8, i;
    cnt &= 0x1F;                             /* the 80186 masks the count */
    if (!cnt) return v;
    switch (op) {
    case 0:                                  /* ROL */
        for (i = 0; i < cnt; i++) v = ((v << 1) | (v & msb ? 1 : 0)) & mask;
        setf(F_CF, v & 1);
        setf(F_OF, ((v & msb) != 0) ^ (v & 1));
        break;
    case 1:                                  /* ROR */
        for (i = 0; i < cnt; i++) v = (v >> 1) | (v & 1 ? msb : 0);
        setf(F_CF, v & msb);
        setf(F_OF, ((v ^ (v << 1)) & msb) != 0);
        break;
    case 2:                                  /* RCL */
        for (i = 0; i < cnt; i++) {
            uint32_t c = cpu.flags & F_CF;
            setf(F_CF, v & msb);
            v = ((v << 1) | c) & mask;
        }
        setf(F_OF, ((v & msb) != 0) ^ ((cpu.flags & F_CF) != 0));
        break;
    case 3:                                  /* RCR */
        for (i = 0; i < cnt; i++) {
            uint32_t c = cpu.flags & F_CF;
            setf(F_CF, v & 1);
            v = (v >> 1) | (c ? msb : 0);
        }
        setf(F_OF, ((v ^ (v << 1)) & msb) != 0);
        break;
    case 4: case 6:                          /* SHL */
        if (cnt > bits) { setf(F_CF, 0); v = 0; }
        else { setf(F_CF, (v << (cnt - 1)) & msb); v = (v << cnt) & mask; }
        setf(F_OF, ((v & msb) != 0) ^ ((cpu.flags & F_CF) != 0));
        if (w) szp16((uint16_t)v); else szp8((uint8_t)v);
        break;
    case 5:                                  /* SHR */
        setf(F_OF, v & msb);
        if (cnt > bits) { setf(F_CF, 0); v = 0; }
        else { setf(F_CF, (v >> (cnt - 1)) & 1); v >>= cnt; }
        if (w) szp16((uint16_t)v); else szp8((uint8_t)v);
        break;
    case 7: {                                /* SAR */
        int32_t s = w ? (int16_t)v : (int8_t)v;
        if (cnt >= bits) { setf(F_CF, s < 0); s = s < 0 ? -1 : 0; }
        else { setf(F_CF, (s >> (cnt - 1)) & 1); s >>= cnt; }
        v = (uint32_t)s & mask;
        setf(F_OF, 0);
        if (w) szp16((uint16_t)v); else szp8((uint8_t)v);
        break;
    }
    }
    return v;
}

static int cond(int c)
{
    int f = cpu.flags, r;
    switch (c >> 1) {
    case 0: r = f & F_OF; break;
    case 1: r = f & F_CF; break;
    case 2: r = f & F_ZF; break;
    case 3: r = f & (F_CF | F_ZF); break;
    case 4: r = f & F_SF; break;
    case 5: r = f & F_PF; break;
    case 6: r = !(f & F_SF) != !(f & F_OF); break;
    default: r = (f & F_ZF) || (!(f & F_SF) != !(f & F_OF)); break;
    }
    return (c & 1) ? !r : !!r;
}

static void divide_error(void) { cpu.ip = ins_ip; cpu_irq(0); }

/* group 3: TEST/NOT/NEG/MUL/IMUL/DIV/IDIV */
static void grp3(int w)
{
    if (!w) {
        uint8_t v = rm8();
        switch (reg) {
        case 0: case 1: alu(4, v, fetch8(), 0); break;
        case 2: wrm8((uint8_t)~v); break;
        case 3: { uint8_t r = (uint8_t)alu(5, 0, v, 0); setf(F_CF, v != 0); wrm8(r); break; }
        case 4: { uint16_t r = (uint16_t)(AL_ * v); cpu.r[AX] = r; setf(F_CF | F_OF, r >> 8); break; }
        case 5: { int16_t r = (int16_t)((int8_t)AL_ * (int8_t)v); cpu.r[AX] = (uint16_t)r;
                  setf(F_CF | F_OF, r != (int8_t)r); break; }
        case 6: {
            uint16_t a = cpu.r[AX];
            if (!v || a / v > 0xFF) { divide_error(); return; }
            cpu.r[AX] = (uint16_t)((a % v) << 8 | (a / v));
            break;
        }
        case 7: {
            int16_t a = (int16_t)cpu.r[AX];
            int q;
            if (!v) { divide_error(); return; }
            q = a / (int8_t)v;
            if (q > 127 || q < -128) { divide_error(); return; }
            cpu.r[AX] = (uint16_t)(((a % (int8_t)v) & 0xFF) << 8 | (q & 0xFF));
            break;
        }
        }
    } else {
        uint16_t v = rm16();
        switch (reg) {
        case 0: case 1: alu(4, v, fetch16(), 1); break;
        case 2: wrm16((uint16_t)~v); break;
        case 3: { uint16_t r = (uint16_t)alu(5, 0, v, 1); setf(F_CF, v != 0); wrm16(r); break; }
        case 4: { uint32_t r = (uint32_t)cpu.r[AX] * v; cpu.r[AX] = (uint16_t)r; cpu.r[DX] = (uint16_t)(r >> 16);
                  setf(F_CF | F_OF, r >> 16); break; }
        case 5: { int32_t r = (int32_t)(int16_t)cpu.r[AX] * (int16_t)v; cpu.r[AX] = (uint16_t)r;
                  cpu.r[DX] = (uint16_t)((uint32_t)r >> 16); setf(F_CF | F_OF, r != (int16_t)r); break; }
        case 6: {
            uint32_t a = (uint32_t)cpu.r[DX] << 16 | cpu.r[AX];
            if (!v || a / v > 0xFFFF) { divide_error(); return; }
            cpu.r[AX] = (uint16_t)(a / v); cpu.r[DX] = (uint16_t)(a % v);
            break;
        }
        case 7: {
            int32_t a = (int32_t)((uint32_t)cpu.r[DX] << 16 | cpu.r[AX]), q;
            if (!v) { divide_error(); return; }
            if (a == INT32_MIN && (int16_t)v == -1) { divide_error(); return; }
            q = a / (int16_t)v;
            if (q > 32767 || q < -32768) { divide_error(); return; }
            cpu.r[AX] = (uint16_t)q; cpu.r[DX] = (uint16_t)(a % (int16_t)v);
            break;
        }
        }
    }
}

/* ---- string instructions ---- */
static void string_op(uint8_t op)
{
    int w = op & 1, src = seg_ovr >= 0 ? seg_ovr : DS;
    int d = (cpu.flags & F_DF) ? -(1 + w) : (1 + w);
    for (;;) {
        if (rep && cpu.r[CX] == 0) break;
        switch (op) {
        case 0x6C: wb(ES, cpu.r[DI], port_in(cpu.r[DX])); cpu.r[DI] += d; break;
        case 0x6D: ww(ES, cpu.r[DI], (uint16_t)(port_in(cpu.r[DX]) | port_in((uint16_t)(cpu.r[DX] + 1)) << 8)); cpu.r[DI] += d; break;
        case 0x6E: port_out(cpu.r[DX], rb(src, cpu.r[SI])); cpu.r[SI] += d; break;
        case 0x6F: { uint16_t v = rw(src, cpu.r[SI]); port_out(cpu.r[DX], (uint8_t)v);
                     port_out((uint16_t)(cpu.r[DX] + 1), (uint8_t)(v >> 8)); cpu.r[SI] += d; break; }
        case 0xA4: wb(ES, cpu.r[DI], rb(src, cpu.r[SI])); cpu.r[SI] += d; cpu.r[DI] += d; break;
        case 0xA5: ww(ES, cpu.r[DI], rw(src, cpu.r[SI])); cpu.r[SI] += d; cpu.r[DI] += d; break;
        case 0xA6: alu(7, rb(src, cpu.r[SI]), rb(ES, cpu.r[DI]), 0); cpu.r[SI] += d; cpu.r[DI] += d; break;
        case 0xA7: alu(7, rw(src, cpu.r[SI]), rw(ES, cpu.r[DI]), 1); cpu.r[SI] += d; cpu.r[DI] += d; break;
        case 0xAA: wb(ES, cpu.r[DI], (uint8_t)cpu.r[AX]); cpu.r[DI] += d; break;
        case 0xAB: ww(ES, cpu.r[DI], cpu.r[AX]); cpu.r[DI] += d; break;
        case 0xAC: SETLO(AX, rb(src, cpu.r[SI])); cpu.r[SI] += d; break;
        case 0xAD: cpu.r[AX] = rw(src, cpu.r[SI]); cpu.r[SI] += d; break;
        case 0xAE: alu(7, AL_, rb(ES, cpu.r[DI]), 0); cpu.r[DI] += d; break;
        case 0xAF: alu(7, cpu.r[AX], rw(ES, cpu.r[DI]), 1); cpu.r[DI] += d; break;
        }
        if (!rep) break;
        cpu.r[CX]--;
        if ((op & 0xF6) == 0xA6 || (op & 0xFE) == 0xAE) {   /* CMPS, SCAS */
            int z = (cpu.flags & F_ZF) != 0;
            if ((rep == 0xF3 && !z) || (rep == 0xF2 && z)) break;
        }
        cpu.icount++;
    }
}

static void daa_das(int sub)
{
    uint8_t al = AL_, old = al;
    int cf = cpu.flags & F_CF;
    if ((al & 0x0F) > 9 || (cpu.flags & F_AF)) {
        al = (uint8_t)(sub ? al - 6 : al + 6);
        setf(F_AF, 1);
    } else setf(F_AF, 0);
    if (old > 0x99 || cf) { al = (uint8_t)(sub ? al - 0x60 : al + 0x60); setf(F_CF, 1); }
    else setf(F_CF, 0);
    SETLO(AX, al);
    szp8(al);
}

static void aaa_aas(int sub)
{
    if ((AL_ & 0x0F) > 9 || (cpu.flags & F_AF)) {
        if (sub) { SETLO(AX, AL_ - 6); SETHI(AX, AH_ - 1); }
        else { cpu.r[AX] = (uint16_t)(cpu.r[AX] + 0x106); }
        setf(F_AF | F_CF, 1);
    } else setf(F_AF | F_CF, 0);
    SETLO(AX, AL_ & 0x0F);
}

/* one instruction */
static void step(void)
{
    uint8_t op;
    seg_ovr = -1;
    rep = 0;
    ins_ip = cpu.ip;
    for (;;) {
        op = fetch8();
        if (op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E) { seg_ovr = (op >> 3) & 3; continue; }
        if (op == 0xF2 || op == 0xF3) { rep = op; continue; }
        if (op == 0xF0) continue;
        break;
    }
    switch (op) {
    /* ALU ops 00-3F */
    case 0x00: case 0x08: case 0x10: case 0x18: case 0x20: case 0x28: case 0x30: case 0x38:
        modrm(); { uint8_t r = (uint8_t)alu(op >> 3, rm8(), get8(reg), 0); if ((op >> 3) != 7) wrm8(r); } break;
    case 0x01: case 0x09: case 0x11: case 0x19: case 0x21: case 0x29: case 0x31: case 0x39:
        modrm(); { uint16_t r = (uint16_t)alu(op >> 3, rm16(), cpu.r[reg], 1); if ((op >> 3) != 7) wrm16(r); } break;
    case 0x02: case 0x0A: case 0x12: case 0x1A: case 0x22: case 0x2A: case 0x32: case 0x3A:
        modrm(); { uint8_t r = (uint8_t)alu(op >> 3, get8(reg), rm8(), 0); if ((op >> 3) != 7) set8(reg, r); } break;
    case 0x03: case 0x0B: case 0x13: case 0x1B: case 0x23: case 0x2B: case 0x33: case 0x3B:
        modrm(); { uint16_t r = (uint16_t)alu(op >> 3, cpu.r[reg], rm16(), 1); if ((op >> 3) != 7) cpu.r[reg] = r; } break;
    case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C:
        { uint8_t r = (uint8_t)alu(op >> 3, AL_, fetch8(), 0); if ((op >> 3) != 7) SETLO(AX, r); } break;
    case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D:
        { uint16_t r = (uint16_t)alu(op >> 3, cpu.r[AX], fetch16(), 1); if ((op >> 3) != 7) cpu.r[AX] = r; } break;
    case 0x06: case 0x0E: case 0x16: case 0x1E: cpu_push(cpu.s[op >> 3]); break;
    case 0x07: case 0x17: case 0x1F: cpu.s[op >> 3] = cpu_pop(); break;
    case 0x0F: {
        uint8_t b = fetch8();
        if (b == 0xFF) { bios_trap(fetch8()); break; }
        cpu.ip = ins_ip; cpu_irq(6);          /* invalid opcode */
        break;
    }
    case 0x27: daa_das(0); break;
    case 0x2F: daa_das(1); break;
    case 0x37: aaa_aas(0); break;
    case 0x3F: aaa_aas(1); break;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: {
        int c = cpu.flags & F_CF;
        cpu.r[op & 7] = (uint16_t)alu(0, cpu.r[op & 7], 1, 1);
        setf(F_CF, c);
        break;
    }
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: {
        int c = cpu.flags & F_CF;
        cpu.r[op & 7] = (uint16_t)alu(5, cpu.r[op & 7], 1, 1);
        setf(F_CF, c);
        break;
    }
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x55: case 0x56: case 0x57: cpu_push(cpu.r[op & 7]); break;
    case 0x54: cpu_push((uint16_t)(cpu.r[SP] - 2)); break;       /* the 8086 pushes the new SP */
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        cpu.r[op & 7] = cpu_pop(); break;
    case 0x60: {                                                   /* PUSHA */
        uint16_t sp = cpu.r[SP];
        int i;
        for (i = 0; i < 8; i++) cpu_push(i == SP ? sp : cpu.r[i]);
        break;
    }
    case 0x61: {                                                   /* POPA */
        int i;
        for (i = 7; i >= 0; i--) { uint16_t v = cpu_pop(); if (i != SP) cpu.r[i] = v; }
        break;
    }
    case 0x62: {                                                   /* BOUND */
        int16_t v, lo, hi;
        modrm();
        v = (int16_t)cpu.r[reg]; lo = (int16_t)rw(ea_seg, ea_off); hi = (int16_t)rw(ea_seg, (uint16_t)(ea_off + 2));
        if (v < lo || v > hi) { cpu.ip = ins_ip; cpu_irq(5); }
        break;
    }
    case 0x68: cpu_push(fetch16()); break;
    case 0x6A: cpu_push((uint16_t)(int8_t)fetch8()); break;
    case 0x69: case 0x6B: {
        int32_t r;
        modrm();
        r = (int32_t)(int16_t)rm16() * (op == 0x69 ? (int16_t)fetch16() : (int8_t)fetch8());
        cpu.r[reg] = (uint16_t)r;
        setf(F_CF | F_OF, r != (int16_t)r);
        break;
    }
    case 0x6C: case 0x6D: case 0x6E: case 0x6F:
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        string_op(op); break;
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        int8_t d = (int8_t)fetch8();
        if (cond(op & 15)) cpu.ip = (uint16_t)(cpu.ip + d);
        break;
    }
    case 0x80: case 0x82: modrm(); { uint8_t r = (uint8_t)alu(reg, rm8(), fetch8(), 0); if (reg != 7) wrm8(r); } break;
    case 0x81: modrm(); { uint16_t r = (uint16_t)alu(reg, rm16(), fetch16(), 1); if (reg != 7) wrm16(r); } break;
    case 0x83: modrm(); { uint16_t r = (uint16_t)alu(reg, rm16(), (uint16_t)(int8_t)fetch8(), 1); if (reg != 7) wrm16(r); } break;
    case 0x84: modrm(); alu(4, rm8(), get8(reg), 0); break;
    case 0x85: modrm(); alu(4, rm16(), cpu.r[reg], 1); break;
    case 0x86: modrm(); { uint8_t t = rm8(); wrm8(get8(reg)); set8(reg, t); } break;
    case 0x87: modrm(); { uint16_t t = rm16(); wrm16(cpu.r[reg]); cpu.r[reg] = t; } break;
    case 0x88: modrm(); wrm8(get8(reg)); break;
    case 0x89: modrm(); wrm16(cpu.r[reg]); break;
    case 0x8A: modrm(); set8(reg, rm8()); break;
    case 0x8B: modrm(); cpu.r[reg] = rm16(); break;
    case 0x8C: modrm(); wrm16(cpu.s[reg & 3]); break;
    case 0x8D: modrm(); cpu.r[reg] = ea_off; break;
    case 0x8E: modrm(); cpu.s[reg & 3] = rm16(); break;
    case 0x8F: modrm(); { uint16_t v = cpu_pop(); wrm16(v); } break;
    case 0x90: break;
    case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
        uint16_t t = cpu.r[AX]; cpu.r[AX] = cpu.r[op & 7]; cpu.r[op & 7] = t; break;
    }
    case 0x98: cpu.r[AX] = (uint16_t)(int8_t)AL_; break;
    case 0x99: cpu.r[DX] = (cpu.r[AX] & 0x8000) ? 0xFFFF : 0; break;
    case 0x9A: {
        uint16_t ip = fetch16(), cs = fetch16();
        cpu_push(cpu.s[CS]); cpu_push(cpu.ip);
        cpu.ip = ip; cpu.s[CS] = cs;
        break;
    }
    case 0x9B: break;
    case 0x9C: cpu_push((uint16_t)(cpu.flags | 0xF000)); break;
    case 0x9D: cpu.flags = (uint16_t)((cpu_pop() & 0x0FD5) | 0xF002); break;
    case 0x9E: cpu.flags = (uint16_t)((cpu.flags & 0xFF00) | (AH_ & 0xD5) | 2); break;
    case 0x9F: SETHI(AX, cpu.flags & 0xFF); break;
    case 0xA0: { int s = seg_ovr >= 0 ? seg_ovr : DS; SETLO(AX, rb(s, fetch16())); break; }
    case 0xA1: { int s = seg_ovr >= 0 ? seg_ovr : DS; cpu.r[AX] = rw(s, fetch16()); break; }
    case 0xA2: { int s = seg_ovr >= 0 ? seg_ovr : DS; wb(s, fetch16(), AL_); break; }
    case 0xA3: { int s = seg_ovr >= 0 ? seg_ovr : DS; ww(s, fetch16(), cpu.r[AX]); break; }
    case 0xA8: alu(4, AL_, fetch8(), 0); break;
    case 0xA9: alu(4, cpu.r[AX], fetch16(), 1); break;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        set8(op & 7, fetch8()); break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        cpu.r[op & 7] = fetch16(); break;
    case 0xC0: modrm(); { uint8_t v = rm8(); wrm8((uint8_t)shift(reg, v, fetch8(), 0)); } break;
    case 0xC1: modrm(); { uint16_t v = rm16(); wrm16((uint16_t)shift(reg, v, fetch8(), 1)); } break;
    case 0xC2: { uint16_t n = fetch16(); cpu.ip = cpu_pop(); cpu.r[SP] += n; break; }
    case 0xC3: cpu.ip = cpu_pop(); break;
    case 0xC4: case 0xC5:
        modrm();
        cpu.r[reg] = rw(ea_seg, ea_off);
        cpu.s[op == 0xC4 ? ES : DS] = rw(ea_seg, (uint16_t)(ea_off + 2));
        break;
    case 0xC6: modrm(); wrm8(fetch8()); break;
    case 0xC7: modrm(); wrm16(fetch16()); break;
    case 0xC8: {                                                   /* ENTER */
        uint16_t size = fetch16(), fp;
        int level = fetch8() & 31, i;
        cpu_push(cpu.r[BP]);
        fp = cpu.r[SP];
        for (i = 1; i < level; i++) { cpu.r[BP] -= 2; cpu_push(rw(SS, cpu.r[BP])); }
        if (level) cpu_push(fp);
        cpu.r[BP] = fp;
        cpu.r[SP] -= size;
        break;
    }
    case 0xC9: cpu.r[SP] = cpu.r[BP]; cpu.r[BP] = cpu_pop(); break;
    case 0xCA: { uint16_t n = fetch16(); cpu.ip = cpu_pop(); cpu.s[CS] = cpu_pop(); cpu.r[SP] += n; break; }
    case 0xCB: cpu.ip = cpu_pop(); cpu.s[CS] = cpu_pop(); break;
    case 0xCC: cpu_irq(3); break;
    case 0xCD: { uint8_t n = fetch8(); cpu_irq(n); break; }
    case 0xCE: if (cpu.flags & F_OF) cpu_irq(4); break;
    case 0xCF:
        cpu.ip = cpu_pop(); cpu.s[CS] = cpu_pop();
        cpu.flags = (uint16_t)((cpu_pop() & 0x0FD5) | 0xF002);
        break;
    case 0xD0: modrm(); { uint8_t v = rm8(); wrm8((uint8_t)shift(reg, v, 1, 0)); } break;
    case 0xD1: modrm(); { uint16_t v = rm16(); wrm16((uint16_t)shift(reg, v, 1, 1)); } break;
    case 0xD2: modrm(); { uint8_t v = rm8(); wrm8((uint8_t)shift(reg, v, cpu.r[CX] & 0xFF, 0)); } break;
    case 0xD3: modrm(); { uint16_t v = rm16(); wrm16((uint16_t)shift(reg, v, cpu.r[CX] & 0xFF, 1)); } break;
    case 0xD4: {                                                   /* AAM */
        uint8_t b = fetch8();
        if (!b) { divide_error(); break; }
        cpu.r[AX] = (uint16_t)((AL_ / b) << 8 | (AL_ % b));
        szp8(AL_);
        break;
    }
    case 0xD5: {                                                   /* AAD */
        uint8_t b = fetch8();
        cpu.r[AX] = (uint8_t)(AL_ + AH_ * b);
        szp8(AL_);
        break;
    }
    case 0xD6: SETLO(AX, (cpu.flags & F_CF) ? 0xFF : 0); break;    /* SALC */
    case 0xD7: { int s = seg_ovr >= 0 ? seg_ovr : DS; SETLO(AX, rb(s, (uint16_t)(cpu.r[BX] + AL_))); break; }
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        modrm(); break;                                            /* no 8087: ignored */
    case 0xE0: case 0xE1: case 0xE2: {
        int8_t d = (int8_t)fetch8();
        int z = (cpu.flags & F_ZF) != 0;
        cpu.r[CX]--;
        if (cpu.r[CX] && (op == 0xE2 || (op == 0xE1 && z) || (op == 0xE0 && !z))) cpu.ip = (uint16_t)(cpu.ip + d);
        break;
    }
    case 0xE3: { int8_t d = (int8_t)fetch8(); if (!cpu.r[CX]) cpu.ip = (uint16_t)(cpu.ip + d); break; }
    case 0xE4: SETLO(AX, port_in(fetch8())); break;
    case 0xE5: { uint8_t p = fetch8(); cpu.r[AX] = (uint16_t)(port_in(p) | port_in((uint16_t)(p + 1)) << 8); break; }
    case 0xE6: port_out(fetch8(), AL_); break;
    case 0xE7: { uint8_t p = fetch8(); port_out(p, AL_); port_out((uint16_t)(p + 1), AH_); break; }
    case 0xE8: { int16_t d = (int16_t)fetch16(); cpu_push(cpu.ip); cpu.ip = (uint16_t)(cpu.ip + d); break; }
    case 0xE9: { int16_t d = (int16_t)fetch16(); cpu.ip = (uint16_t)(cpu.ip + d); break; }
    case 0xEA: { uint16_t ip = fetch16(), cs = fetch16(); cpu.ip = ip; cpu.s[CS] = cs; break; }
    case 0xEB: { int8_t d = (int8_t)fetch8(); cpu.ip = (uint16_t)(cpu.ip + d); break; }
    case 0xEC: SETLO(AX, port_in(cpu.r[DX])); break;
    case 0xED: cpu.r[AX] = (uint16_t)(port_in(cpu.r[DX]) | port_in((uint16_t)(cpu.r[DX] + 1)) << 8); break;
    case 0xEE: port_out(cpu.r[DX], AL_); break;
    case 0xEF: port_out(cpu.r[DX], AL_); port_out((uint16_t)(cpu.r[DX] + 1), AH_); break;
    case 0xF4: cpu.halted = 1; break;
    case 0xF5: cpu.flags ^= F_CF; break;
    case 0xF6: modrm(); grp3(0); break;
    case 0xF7: modrm(); grp3(1); break;
    case 0xF8: setf(F_CF, 0); break;
    case 0xF9: setf(F_CF, 1); break;
    case 0xFA: setf(F_IF, 0); break;
    case 0xFB: setf(F_IF, 1); break;
    case 0xFC: setf(F_DF, 0); break;
    case 0xFD: setf(F_DF, 1); break;
    case 0xFE: {
        int c = cpu.flags & F_CF;
        modrm();
        if (reg > 1) { cpu.ip = ins_ip; cpu_irq(6); break; }
        wrm8((uint8_t)alu(reg ? 5 : 0, rm8(), 1, 0));
        setf(F_CF, c);
        break;
    }
    case 0xFF: {
        modrm();
        switch (reg) {
        case 0: case 1: { int c = cpu.flags & F_CF; wrm16((uint16_t)alu(reg ? 5 : 0, rm16(), 1, 1)); setf(F_CF, c); break; }
        case 2: { uint16_t t = rm16(); cpu_push(cpu.ip); cpu.ip = t; break; }
        case 3: { uint16_t ip = rw(ea_seg, ea_off), cs = rw(ea_seg, (uint16_t)(ea_off + 2));
                  cpu_push(cpu.s[CS]); cpu_push(cpu.ip); cpu.ip = ip; cpu.s[CS] = cs; break; }
        case 4: cpu.ip = rm16(); break;
        case 5: { uint16_t ip = rw(ea_seg, ea_off), cs = rw(ea_seg, (uint16_t)(ea_off + 2)); cpu.ip = ip; cpu.s[CS] = cs; break; }
        case 6: { uint16_t v = rm16(); cpu_push(v); break; }
        default: cpu.ip = ins_ip; cpu_irq(6); break;
        }
        break;
    }
    default:                                                       /* 63-67, F1: invalid on the 186 */
        cpu.ip = ins_ip;
        cpu_irq(6);
        break;
    }
}

#ifndef PICO_BUILD
#include <stdio.h>
#include <stdlib.h>
static long trace_n = -1;
#endif

void cpu_run(int n)
{
#ifndef PICO_BUILD
    if (trace_n < 0) trace_n = getenv("MCMD_TRACE") ? atol(getenv("MCMD_TRACE")) : 0;
#endif
    while (n-- > 0 && !cpu.halted && !mc_quit) {
        int tf = cpu.flags & F_TF;
#ifndef PICO_BUILD
        {
            static long dump_at = -1;
            if (dump_at < 0) { const char *e = getenv("MCMD_DUMPAT"); dump_at = e ? strtol(e, 0, 16) : 0; }
            if (dump_at && ((uint32_t)cpu.s[CS] << 16 | cpu.ip) == (uint32_t)dump_at) {
                FILE *f = fopen(getenv("MCMD_DUMPFILE"), "wb");
                uint32_t a;
                for (a = 0; a < 0x100000 && f; a++) fputc(gmem_rb(a), f);
                if (f) fclose(f);
                exit(3);
            }
        }
        if (trace_n > 0) {
            trace_n--;
            fprintf(stderr, "%04X:%04X %02X %02X %02X  ax=%04X bx=%04X cx=%04X dx=%04X sp=%04X si=%04X di=%04X bp=%04X ds=%04X es=%04X ss=%04X fl=%04X\n",
                    cpu.s[CS], cpu.ip, gmem_rb(((uint32_t)cpu.s[CS] << 4) + cpu.ip), gmem_rb(((uint32_t)cpu.s[CS] << 4) + cpu.ip + 1),
                    gmem_rb(((uint32_t)cpu.s[CS] << 4) + cpu.ip + 2), cpu.r[AX], cpu.r[BX], cpu.r[CX], cpu.r[DX], cpu.r[SP], cpu.r[SI], cpu.r[DI], cpu.r[BP],
                    cpu.s[DS], cpu.s[ES], cpu.s[SS], cpu.flags);
        }
#endif
        step();
        cpu.icount++;
        if (tf && (cpu.flags & F_TF)) cpu_irq(1);
        /* an interrupt waits for the instruction after a segment load (MOV SS) */
        if ((cpu.flags & F_IF) && n > 0) {
            int v = bios_irq_pending();
            if (v >= 0) cpu_irq(v);
        }
    }
}
#endif

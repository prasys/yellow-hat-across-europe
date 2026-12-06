/*
 * use32.c - MATE.EXE's segment 11, which pcrecomp cannot lift: 386 code.
 *
 * Segment 11 (606 bytes) holds the game's three blitters, written for a
 * 32-bit code segment. Each starts with a test that is false in 32-bit mode
 * (xor eax,eax / mov ah,80h / add eax,eax: a carry only at 16 bits); the
 * first call, made in 16-bit mode, jumps back to a stub that reads the
 * segment's own descriptor with DPMI (INT 31h, 0Bh), sets its D bit and
 * writes it back (0Ch). The IRET from that INT reloads CS, so from there on
 * the segment runs as 32-bit code. pcrecomp's NE lifter decodes every code
 * segment as 16-bit, which turns these into nonsense (the stub loops for
 * ever), so scripts/lift_mate.sh drops the lifted segment 11 and these are
 * the three routines, written from their 32-bit disassembly (docs/NOTES-MATE.md,
 * "Segment 11"). They are called far from 16-bit code (a 4-byte return
 * address) and pop their arguments (PASCAL); addresses are 32-bit offsets
 * into the selectors, so a row may run past 64 KB into a huge block's next
 * tile, which is contiguous here as it was there.
 *
 * Linked with the lift (the other segments call seg011_0024 ... directly);
 * these need nothing of it but cpu.h.
 */
#include <stdint.h>
#include "win16_rt.h"

void seg011_0024(CPU *cpu);
void seg011_0114(CPU *cpu);
void seg011_020C(CPU *cpu);

static uint32_t arg32(CPU *cpu, int at) { return mem_read32(cpu, cpu->ss, (uint16_t)(cpu->sp + at)); }
static uint16_t arg16(CPU *cpu, int at) { return mem_read16(cpu, cpu->ss, (uint16_t)(cpu->sp + at)); }

/* The keyed blits' arguments, after the far return address (sp + 4):
 * key (word: its low byte), source skip, destination skip, rows, width
 * (dwords), the source (far: offset, selector), the destination (dword
 * offset, word selector): 28 bytes. A skip is the pitch: the width is taken
 * off it before each row is stepped. */
typedef struct { uint8_t key; uint32_t sskip, dskip, rows, width; uint8_t *s, *d; } keyed_t;
static int keyed_args(CPU *cpu, keyed_t *k) {
    k->key = (uint8_t)arg16(cpu, 4);
    k->sskip = arg32(cpu, 6), k->dskip = arg32(cpu, 10), k->rows = arg32(cpu, 14), k->width = arg32(cpu, 18);
    uint16_t soff = arg16(cpu, 22), ssel = arg16(cpu, 24), dsel = arg16(cpu, 30);
    uint32_t doff = arg32(cpu, 26);
    k->s = cpu->mem + cpu->sel_base[ssel] + soff, k->d = cpu->mem + cpu->sel_base[dsel] + doff;
    cpu->es = dsel;
    return k->width != 0 && k->rows != 0;
}
static void keyed_done(CPU *cpu, uint8_t key) {
    cpu->ah = key, cpu->ecx = 0, cpu->edx = 0;
    cpu->sp = (uint16_t)(cpu->sp + 4 + 0x1C);
}

/* 11:0024: the source's pixels that are not the key, onto the destination. */
void seg011_0024(CPU *cpu) {
    keyed_t k;
    if (keyed_args(cpu, &k))
        for (uint32_t y = 0; y < k.rows; y++) {
            for (uint32_t x = 0; x < k.width; x++) if (k.s[x] != k.key) k.d[x] = k.s[x];
            k.s += k.sskip, k.d += k.dskip;              /* the skip is the pitch: width taken off, width stepped */
        }
    keyed_done(cpu, k.key);
}
/* 11:0114: where the source is not the key, the destination's pixel back
 * into the source (what was under a shape, saved). Its last 0-3 pixels of a
 * row are copied the other way, as 11:0024 does: the original's own tail
 * loop, kept as it is. */
void seg011_0114(CPU *cpu) {
    keyed_t k;
    if (keyed_args(cpu, &k))
        for (uint32_t y = 0; y < k.rows; y++) {
            uint32_t whole = k.width & ~3u, x = 0;
            for (; x < whole; x++) if (k.s[x] != k.key) k.s[x] = k.d[x];
            for (; x < k.width; x++) if (k.s[x] != k.key) k.d[x] = k.s[x];
            k.s += k.sskip, k.d += k.dskip;
        }
    keyed_done(cpu, k.key);
}
/* 11:020C: a rectangle copied (rep movsd, rep movsb: forwards). Arguments:
 * source skip, destination skip, rows, width (dwords), the source (far),
 * the destination (dword offset, word selector): 26 bytes. */
void seg011_020C(CPU *cpu) {
    uint32_t sskip = arg32(cpu, 4), dskip = arg32(cpu, 8), rows = arg32(cpu, 12), width = arg32(cpu, 16);
    uint16_t soff = arg16(cpu, 20), ssel = arg16(cpu, 22), dsel = arg16(cpu, 28);
    uint32_t doff = arg32(cpu, 24);
    uint8_t *s = cpu->mem + cpu->sel_base[ssel] + soff, *d = cpu->mem + cpu->sel_base[dsel] + doff;
    cpu->es = dsel;
    if (width && rows)
        for (uint32_t y = 0; y < rows; y++) {
            for (uint32_t x = 0; x < width; x++) d[x] = s[x];
            s += sskip, d += dskip;
        }
    cpu->ecx = 0, cpu->edx = 0;
    cpu->sp = (uint16_t)(cpu->sp + 4 + 0x1A);
}

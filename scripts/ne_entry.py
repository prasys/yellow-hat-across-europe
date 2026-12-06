"""Write win16_entry.c: what the Win16 host needs to know of a lifted NE.

The host (src/runtime/win16) is built with no lift in sight, so the little
it needs of the game's EXE is linked instead: its segment table (number,
flags, where in the file, how big), the entry point, DGROUP and its stack
and heap, and the guard base the lifted code compares selectors with (from
the lift's mem_layout.h, which this file includes). The host checks the
table against the EXE it is started with and loads the segments from it.

    python ne_entry.py MATE.EXE > build/mate/gen/win16_entry.c
"""
import struct
import sys


def main():
    path = sys.argv[1]
    with open(path, 'rb') as f:
        data = f.read()
    ne = struct.unpack_from('<I', data, 0x3C)[0]
    if data[ne:ne + 2] != b'NE':
        sys.exit(f'{path}: not an NE file')
    (flags, auto_seg, heap, stack, ip, cs, sp, ss, nseg) = struct.unpack_from('<HHHHHHHHH', data, ne + 0x0C)
    seg_tab = ne + struct.unpack_from('<H', data, ne + 0x22)[0]
    shift = struct.unpack_from('<H', data, ne + 0x32)[0]
    rows, dgroup_size = [], 0
    for i in range(nseg):
        off, length, sflags, alloc = struct.unpack_from('<HHHH', data, seg_tab + 8 * i)
        file_off = off << shift
        file_len = length if (length or not off) else 0x10000
        min_alloc = alloc or 0x10000
        rows.append(f'    {{ {i + 1}, 0x{sflags:04X}u, {file_off}u, {file_len}u, {min_alloc}u }},')
        if i + 1 == auto_seg:
            dgroup_size = max(min_alloc, file_len)
    if not sp:
        # Windows puts the stack at the top of DGROUP: statics, heap, stack.
        sp = min(dgroup_size + heap + stack, 0xFFFE) & ~1
    print('/* win16_entry.c - written by scripts/ne_entry.py from the lifted EXE. Do not edit, never commit. */')
    print('#include <stdint.h>')
    print('#include "mem_layout.h"')
    print('typedef struct { uint16_t number, flags; uint32_t file_off, file_len, min_alloc; } madeline_ne_seg_t;')
    print(f'const madeline_ne_seg_t madeline_ne_segs[{max(nseg, 1)}] = {{')
    print('\n'.join(rows) if rows else '    { 0, 0, 0, 0, 0 },')
    print('};')
    print(f'const uint32_t madeline_ne_seg_count = {nseg}u;')
    print('const uint32_t madeline_ne_guard_base = RECOMP_GUARD_BASE;')
    print(f'const uint16_t madeline_ne_entry_cs = {cs}, madeline_ne_entry_ip = 0x{ip:04X}, '
          f'madeline_ne_dgroup = {ss or auto_seg}, madeline_ne_entry_sp = 0x{sp:04X};')
    print(f'const uint16_t madeline_ne_heap_size = 0x{heap:04X}, madeline_ne_stack_size = 0x{stack:04X};')
    print(f'/* NE flags 0x{flags:04X}, auto data segment {auto_seg} */')


if __name__ == '__main__':
    main()

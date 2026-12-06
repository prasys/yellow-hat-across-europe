/*
 * mem_layout.h - the host's stand-in for the lift's own mem_layout.h.
 *
 * pcrecomp's runtime/win16/cpu.h includes "mem_layout.h", which the lift
 * writes (build/<game>/gen/runtime/mem_layout.h) with the layout of one
 * game's segments compiled in as constants. The host is built without any
 * lift (make STUB=1, a release's prebuilt objects), so it finds this file
 * instead, first on its include path; the lifted code finds the lift's.
 *
 * Only one of the lift's values matters to code the two share: the base the
 * unmapped selectors point at, which the lifted code compares with (cpu.h's
 * cpu_lar / cpu_lsl, Borland's pointer checks). The host takes it from the
 * lift at link time (win16_entry.c) and lays everything else out itself
 * (ne_loader.c), so the rest is left unusable here on purpose.
 */
#ifndef MADELINE_WIN16_HOST_MEM_LAYOUT_H
#define MADELINE_WIN16_HOST_MEM_LAYOUT_H
#include <stdint.h>
extern const uint32_t madeline_ne_guard_base;    /* the lift's RECOMP_GUARD_BASE (win16_entry.c) */
#define RECOMP_GUARD_BASE madeline_ne_guard_base
/* cpu_alloc_mem's: the host does not use it (ne_loader.c maps the segments). */
#define RECOMP_NUM_SEG    (-1)
#define RECOMP_IMAGE_SIZE 0u
#define SEG_SEGMENT_BASE  madeline_ne_no_layout
extern const uint32_t madeline_ne_no_layout[1];
#endif

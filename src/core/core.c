/*
 * core.c - the runtime the core is working for, and the things that move
 * while the game waits.
 *
 * A game of 1995-96 waits by spinning (on its clock, or on an empty message
 * queue); the runtime notices the spin and calls madeline_core_tick, which is
 * the only place sound and the test script advance.
 */
#include <stddef.h>
#include "core.h"

const madeline_runtime_ops_t *madeline_ops;
const madeline_game_t *madeline_game;

void madeline_core_set_ops(const madeline_runtime_ops_t *ops) { madeline_ops = ops; }

void madeline_core_tick(uint32_t now, void (*runtime_tick)(uint32_t now_ms)) {
    madeline_audio_tick();
    madeline_debug_tick(now);
    if (runtime_tick) runtime_tick(now);                 /* the game's own (skip the intro, type the name) */
    madeline_pad_tick(now);
    madeline_osk_tick(now);
    madeline_display_pointer();
}

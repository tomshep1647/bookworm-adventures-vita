/* fastpath.h - C versions of the two script functions a valid word spends its update in (docs/leaks.md "Tick cost", docs/fastpath.md):
 * Particle:Update (scripts/Particle.lua:59) and AnimationClass:Update (scripts/AnimationClass.lua:167). Portable C99, VM API only. */
#ifndef FASTPATH_H
#define FASTPATH_H
#include "lvm.h"

/* Replaces Particle.Update and AnimationClass.Update with natives when both globals hold exactly the bytecode these were translated from
 * (proto line, size and a hash of the code). The originals are kept (registry) and run whenever a guard fails, so behaviour cannot differ
 * except in time. Returns the number installed (0..2); msg gets one log line. Safe to call again (no-op once installed). */
int fast_install(VM *L, char *msg, size_t msgsz);
extern int fast_enabled;          /* 0: every call goes to the original Lua function (A/B runs and the equivalence test) */
typedef struct { unsigned long part_fast, part_slow, anim_fast, anim_slow; } FastStats;
FastStats fast_stats(int reset);
/* the original Lua functions (NILV if not installed): the equivalence test calls them side by side with the natives */
Value fast_orig_particle(void);
Value fast_orig_anim(void);
#endif

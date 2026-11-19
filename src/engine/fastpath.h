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
/* why a Particle:Update took the Lua path: prevent_offscreen = true (it calls the image's GetCelWidth/Height), a missing/non-number field of the particle,
 * no mAnim table or its offsets, mAnim.mColor.a missing while fading, math.abs/sqrt not the VM's own, other (disabled, bad self) */
enum { PW_OFFSCREEN, PW_FIELDS, PW_ANIM, PW_COLOR, PW_MATH, PW_OTHER, PW_N };
typedef struct { unsigned long part_fast, part_slow, anim_fast, anim_slow, part_why[PW_N], part_offscreen_c, part_offscreen_done; } FastStats;   /* offscreen_c: Update(true) run in C; _done: of those, ended off screen */
FastStats fast_stats(int reset);
/* the host's Image:GetCelWidth / GetCelHeight natives (pure, return one number). Once set, Particle:Update(true) (prevent_offscreen, lines 99-106: the gravestone,
 * the altar and explosion particles) runs in C too when the particle's mAnim.mImage resolves to exactly these. */
void fast_set_cel_natives(CFn w, CFn h);
/* the original Lua functions (NILV if not installed): the equivalence test calls them side by side with the natives */
Value fast_orig_particle(void);
Value fast_orig_anim(void);
/* common.FirstAvailableIndex in C (common.lua:270), same bytecode check; the original runs when the global `next` was replaced or t is not a table. 1 if installed. */
int fast_install_fai(VM *L, char *msg, size_t msgsz);
Value fast_orig_fai(void);
#endif

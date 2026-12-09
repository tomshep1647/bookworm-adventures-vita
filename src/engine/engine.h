/* engine.h - the C side of the game: what WinBAD.exe gave the Lua scripts, rebuilt from the call sites and the exe's
 * string table (docs/engine_api.md). Portable C99; drawing goes to canvases (src/gfx/canvas.h), so it runs headless.
 *
 * Lua sees:
 *   - IMAGE_* / FONT_* / SOUND_* globals for every resources.xml entry (tables with methods; loaded on first use);
 *   - profile.*, sexy.* (the exe's names; lowercase profile.get/set/save as aliases, TODO(verify));
 *   - the app object (gCApp after GameApp is created) with GetImage/GetFont and friends;
 *   - image objects (GetWidth/GetCelWidth/..., Create/GetGraphics/Clear for "!__" scratch images) and graphics
 *     objects (SetColor, FillRect, DrawImage, DrawString, ...).
 * A method we do not have yet logs "MISSING native Class:Name" once and returns nil, so boot logs list the gaps
 * instead of stopping at the first one. Natives we deliberately leave silent (audio for now) log "stub" once.
 */
#ifndef ENGINE_H
#define ENGINE_H
#include "canvas.h"
#include "font.h"
#include "image.h"
#include "lvm.h"

typedef void (*EngLogFn)(const char *line);
void eng_set_log(EngLogFn fn);              /* default: stdout */
void eng_log(const char *fmt, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* mount the data, read resources.xml, create the VM and register every native. 0 or -1 with err. */
int eng_init(const char *data, char *err, int errsz);
/* the original's start-up, as far as it can be inferred (docs/mainmenu.md step 1). Returns the number of failed steps. */
int eng_boot(void);
void eng_shutdown(void);
VM *eng_vm(void);

/* for C screens (the main menu): resources by id ("IMAGE_MM_BG", "FONT_LARGE"), loaded on first use; NULL if the
 * id is unknown or fails to load (the reason is logged once) */
const Image *eng_image(const char *id, int *cols, int *rows);
const Font *eng_font(const char *id);

/* call a global Lua function by dotted path ("main.NeedsIntroCutscene") with no arguments; 0 = ok. The first result
 * is copied to *out (may be NULL). Errors are logged with the script's file:line. */
int eng_call(const char *path, Value *out);

/* the screen painter: Graphics objects handed to the battle's Draw functions (eng_screen_graphics) draw through it */
struct Painter;
void eng_set_painter(struct Painter *p);

/* the battle (docs/battle_plan.md): Adventure click -> BookManager -> StartGame, map and loading screen skipped. 0 = ok */
int eng_battle_start(void);
/* battle input (game pixels; button 1 = left, 3 = right; keys are GFX_KEY_*): docs/battle_plan.md section 9 */
void eng_battle_mouse_move(int x, int y);
void eng_battle_mouse(int x, int y, int button, int down);
void eng_battle_key(int gfx_key);
void eng_battle_board(char out[17]);
void eng_battle_puzzle_word(char *out, int outsz);   /* tests: the riddle answer (T28), "" if none */
int eng_battle_spell(const char *word);              /* tests: select the tiles spelling word (T28); 0 if the board cannot */
const char *eng_test_arena_step(void);              /* tests (T44): one step through the Arena: a checkpoint clicked through, the hall left, or the boss set to a quarter heart and CAT attacked */
int eng_battle_autoword(char *out, int outsz);       /* tests: spell the first valid 3-letter word on the board; returns the tiles added */                 /* tests: the 16 cells row by row, '.' empty, lowercase = in the word row */
extern double eng_slow_tick_ms;
extern int eng_materialize_trace;                   /* log every created image that stops recording (debugging) */
extern double eng_materialize_log_ms;               /* log materializations of created images slower than this (ms) */
extern double eng_slow_native_ms;                   /* natives slower than this are logged (T3 diagnostics; the PC driver lowers it) */
extern int eng_slow_tick_prof;                     /* updates slower than this are logged (default 20) */
int eng_battle_over(void);
extern int eng_audio_on;                            /* T30: the host opened a sound device (audio.h) */
void eng_music_menu(void);                          /* T30: the main menu's song */
void eng_audio_tick(double dt);
void eng_seed_random(unsigned long seed);            /* T32: the letters and sexy.NextRand; the tests keep the fixed default */
int eng_play_sound(const char *global);             /* T30: a SOUND_* by name (the C++ screens); 1 if it plays */
int eng_sound_playing(const char *global);                     /* T30: delayed/chained sounds and the music queue; every frame */
void eng_battle_quit_reset(void);
int eng_battle_quit_wanted(void);                   /* T9: the battle menu's Quit To Main Menu was confirmed and the curtain is closed: the host shows the main menu; the next
                                                     * Adventure needs a fresh engine (eng_restart) */
int eng_battle_menu_open(void);                     /* T9: 0 closed, 1 the menu, 2 "are you sure?" */
int eng_battle_restart_wanted(void);                /* the curtain is closed and a fresh engine is wanted: Lex lost (the same chapter again) or the map chose the next
                                                     * chapter (eng_battle_chapter). The host calls eng_restart, preloads, then curtain_open() */
int eng_restart(const char *data, void (*progress)(double), char *err, int errsz);   /* a fresh engine behind the curtain; the whole profile is carried over */
extern int eng_debug_chapter, eng_debug_stage;     /* T15: the next battle start plays this chapter from this enemy (1-based), once; 0 = off */
extern int eng_debug_book;                          /* with eng_debug_chapter: the book (1-3); 0 = book 1 */
extern int eng_cp_autoskip;                         /* T26: dialogs click themselves through (the headless tests; the Vita shows them) */
extern int eng_arena;                              /* T44: the next battle start is the Arena (timed mode: main.SetTimedMode(true), the TimedMode book) */
extern int eng_debug_prior_done;                    /* with eng_debug_chapter: mark the book's earlier chapters done in the profile */
int eng_battle_chapter(void);                       /* the chapter eng_battle_start plays (1 at first; the map's choice after a win) */
char *eng_profile_dump(size_t *len);                /* the profile as bytes (malloc'd; our own format, engine.c) */
int eng_profile_load(const char *data, size_t len); /* merges a dump into the profile; 0 = ok */
extern const char *eng_options_file;                /* T36: the Options dialog's settings (Vita: ux0:data/bookworm/options.txt); NULL = memory only */
int eng_options_fx(void);                           /* the Options "Extra Effects" box (ours): scramble animation, gem glints, hit shake */
int eng_options_widescreen(void);                   /* the Options "Widescreen" box: stretch the 800x600 picture over the whole screen */
void eng_options_open(const char *from);            /* T36: the Options dialog (options.inc); the host draws it over its screen and routes input to it */
int eng_options_active(void);
void eng_options_draw(struct Painter *pt);
void eng_options_mouse(int x, int y, int down);     /* down 1 press, 0 release, -1 move */
void eng_options_key(int gfx_key);
void eng_reallyquit_open(void);                     /* T37: "Really Quit?" over the main menu (reallyquit.inc); drawn and fed like Options */
int eng_reallyquit_active(void);
void eng_reallyquit_draw(struct Painter *pt);
void eng_reallyquit_mouse(int x, int y, int down);
void eng_reallyquit_key(int gfx_key);
int eng_reallyquit_take_quit(void);                  /* 1 once after Quit was chosen: the host says goodbye and quits */
extern const char *eng_users_dir;                   /* T38: the users' folder (Vita: ux0:data/bookworm); NULL = one profile in memory (the tests) */
void eng_users_load(void);                           /* the list; sets eng_profile_file to the current user's; before eng_boot */
const char *eng_users_current_name(void);
const char *eng_text(const char *id, const char *fallback); /* the original's menu/dialog line ID from properties/exetext.txt (tools/exe_text.py); fallback if absent */
void eng_users_open(void);                           /* "SELECT A USER" (users.inc); drawn and fed like Options */
int eng_users_active(void);
void eng_users_draw(struct Painter *pt);
void eng_users_mouse(int x, int y, int down);
void eng_users_key(int gfx_key);
void eng_users_tick(void);                           /* every frame: typed text into New User */
int eng_users_take_switched(void);
int eng_dialog_open(void);
int eng_menu_announce(void);                          /* the main menu: Lex says what a finished book unlocked (profile Needs*Dialog); 1 = a panel is up */
int eng_menu_cp_active(void);
void eng_menu_cp_tick(double dt);
void eng_menu_cp_draw(struct Painter *pt);
void eng_menu_cp_mouse(int x, int y, int down);
void eng_menu_cp_key(int gfx_key);
int eng_menu_credits_start(void);                    /* the Options' Credits on the main menu (credits.inc) */
int eng_menu_credits_active(void);
void eng_menu_credits_tick(double dt);
void eng_menu_credits_draw(struct Painter *pt);
void eng_menu_credits_input(void);
extern int eng_tip_pointer;                         /* tooltip.inc: 1 while the pointer is a mouse (tooltips on hover), 0 after a touch (the pad shows them) */
int eng_mp_open(void);                               /* Clips and Giggles (statsbook.inc): the StatsBook as the media player, over the main menu */
int eng_tome_open(void);                             /* T45: the Tome of Knowledge (statsbook.inc) over the main menu: the scripts' StatsBook; 0 = open */
int eng_tome_active(void);
void eng_tome_update(void);                          /* every frame while open */
void eng_tome_draw(struct Painter *pt);
void eng_tome_mouse(int x, int y, int down);
void eng_tome_key(int gfx_key);                           /* Options, Really Quit? or the users' dialogs is up (the Vita keeps Start from quitting then) */                   /* 1 once after the user changed: the host refreshes the menu and starts a fresh engine for the next game */
extern void (*eng_text_input_hook)(int on);          /* the host's text entry (gfx_text_input / gfx_text_take) */
extern int (*eng_text_take_hook)(char *out, int outsz);
extern const char *eng_profile_file;                /* T8: the profile's file (Vita: ux0:data/bookworm/profile.dat); NULL = memory only (the tests) */
int eng_profile_write(void);                        /* profile.Save: the whole profile to eng_profile_file; 0 = ok */
int eng_profile_read(void);                         /* eng_boot calls it: the saved profile over the defaults; 0 = ok or no file yet */
const char *eng_battle_state_name(void);           /* the BattleEngine's state as last seen (IDLE, ATTACK, DYING, ...) */
void eng_load_stats(unsigned long *n, double *ms);   /* image decodes + pam loads so far, and their total time (slow-frame reports) */
int eng_battle_word_drawn(int *behind);              /* tests: word-row tiles drawn in the last eng_battle_draw; *behind = 1 if drawn behind the creatures (a submitted word) */
const char *eng_battle_focus_name(void);            /* the pad focus: "grid" (eng_battle_cursor) or "scramble", "attack", "menu" */
int eng_battle_cursor(void);                         /* the D-pad cursor's cell (0..15), -1 when hidden (not used yet, or no tiles on the board) */
extern int eng_cursor_overlay;                     /* 1: draw our D-pad cursor frame over the board (the Vita app); 0 by default */
void eng_battle_fix_board(const char *letters16);   /* tests and screenshots: use these 16 letters instead of the placeholder draw */
/* word state for the checks: number of selected tiles, the word (Qu spelled QU), valid, Attack lit */
int eng_battle_word(char *out, int outsz, int *valid, int *attack_lit);
int eng_dict_check(const char *word);               /* 1 if the word (3+ letters) is in data/compressed.txt */
int eng_dump_data(const char *path);      /* tools/battle_data.py: creatures, effects, items, treasures, constants as JSON */
int eng_eval(const char *code, char *out, int outsz);
/* T43: the mini-games menu (the hut, over the main menu) and unlocked mode: eng_hut_picked() once a game is chosen (the host closes the curtain and starts the
 * battle path, which runs it); after the game the quit path is taken and eng_minigame_back_to_hut() says to open the hut again */
/* T47: the cutscenes. eng_cutscene_take: a film the scripts asked for (images/cutscenes/NAME.swf; ours plays NAME.mp4 from the overlay), once; the host
 * plays it and then calls eng_cutscene_done (the scripts' callback). eng_intro_cutscene: before the main menu's Adventure starts the battle, a film owed first. */
int eng_cutscene_take(char *swf, int n); int eng_cutscene_pending(void); void eng_cutscene_done(void); int eng_intro_cutscene(char *swf, int n);
int eng_hut_open(void); int eng_hut_active(void); void eng_hut_update(double dt); void eng_hut_draw(struct Painter *pt); void eng_hut_mouse(int x, int y, int down);
/* T46: the Hall of Fame (hof.inc): from the main menu, or after an unlocked mini-game (eng_hof_after_game: the Mini-Games page with Play Again; then
 * eng_hof_picked() says to start the game again as the hut does) */
int eng_hof_open(void); int eng_hof_after_game(void); int eng_hof_active(void); void eng_hof_draw(struct Painter *pt); void eng_hof_mouse(int x, int y, int down);
void eng_hof_key(int key); int eng_hof_picked(void);
void eng_hut_key(int key); int eng_hut_picked(void); int eng_minigame_back_to_hut(void); int eng_minigame_active(void);   /* debugging: run a Lua chunk, first result as text */
typedef struct { unsigned long frames, ticks, dropped, snapped; double tick_s, tick_worst_s, update_s; } EngBattleStats;   /* since the last reset; times need vm_gc_clock; snapped: frames counted as whole 60 Hz frames (ticksched.h) */
int eng_battle_preload(struct Painter *pt);        /* decode and upload the scene's images, one frame, one collection; call after eng_battle_start, before the loop */
void eng_battle_reset_clock(void);                 /* after loading: forget owed time */
EngBattleStats eng_battle_stats(int reset);
/* leak report: what is alive right now (see tests/soak.c, docs/leaks.md). list[] = the biggest array-like members of the battle objects. */
typedef struct {
    unsigned long pam_live, pam_made, pam_dropped, gfx_slots, img_slots, cobjs, linked, registry;
    unsigned long tables, closures, strings;
    struct { char name[40]; unsigned long n; } list[8]; int nlist;
} EngLive;
EngLive eng_live_counts(void);
#define EngSoftHeadroom ((size_t)8 << 20)         /* collect at a safe point when the collectable heap has grown by this much since the last collection */
void eng_gc_set_freeze(int on);                    /* before eng_battle_preload; default on */
#define EngGcSlice 0.002                          /* seconds of collector work per frame while a cycle runs */
int eng_gc_step(void);                              /* call between frames: one time slice of the incremental collector when a cycle is due or running; returns 1 when a cycle completed */
void eng_gc_configure(int incremental, double slice_s, size_t soft_headroom);   /* 0 values keep the current slice / headroom; incremental 0 = one full collection at the soft limit (the old way) */
#define ENG_GC_HIST 7                             /* pause lengths: <0.5, 0.5-1, 1-2, 2-4, 4-8, 8-16, >=16 ms */
typedef struct { unsigned long slices, cycles, hist[ENG_GC_HIST], cur_slices, last_cycle_slices, most_slices; double total_s, worst_s, cur_s, last_cycle_s; } EngGcStats;
EngGcStats eng_gc_stats(void);                      /* every eng_gc_step call that did work is one pause */
int eng_gc_stats_text(char *out, int outsz);       /* the histogram as text */
void eng_gc_step_stats(unsigned long *n, double *total_s, double *worst_s);   /* cycles completed, time in all slices, the longest slice */
int eng_test_set_color_table(int r, int g, int b, int a, unsigned char out[4]);   /* test hook: Graphics:SetColor(Color table) and the resulting state */
int eng_attack_fx_state(int *frame, int *stopped, int *nframes);                  /* test hook: the Attack glow PAM (0 if not created yet) */
/* Heap report (debugging; tests/soak.c and the Vita debug mode): one full collection, then what is alive. cls[] = the biggest groups of tables by class
 * (the global the metatable's __index is stored under; "(plain)" = no metatable, "(anon)" = a class no global names). id is stable for the session. */
typedef struct {
    unsigned long heap_before_kb, heap_kb, frozen_kb, tables, table_kb, closures, strings, string_kb, groups;
    double collect_ms;
    struct { char name[32]; const void *id; unsigned long n, kb; } cls[16]; int ncls;
} EngHeapReport;
EngHeapReport eng_heap_report(void);
int eng_heap_report_text(const EngHeapReport *r, char *out, int outsz);   /* the classes as " Name=count ..." */
unsigned long long eng_insn_count(void);          /* VM instructions executed so far (deterministic cost measure) */
void eng_gc_collect(void);                         /* a full collection between frames (nothing from C is held outside the registry/stack then) */
int eng_battle_update(double dt);           /* game time passes (100 updates/s inside); returns the updates run */
void eng_battle_draw(struct Painter *pt);   /* one frame through the painter */

/* counts for reports */
int eng_missing_count(void);

#endif

/* logtest.c - the app logger (src/vita/applog.c, PC backend): lines land in the file immediately, partial printf
 * output is joined into lines, a log that cannot be opened reports FAILED with the reason, and a log that becomes
 * writable again records how many lines were lost.  usage: logtest TMPDIR
 */
#include "applog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int g_pass, g_fail;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char buf[8192];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}
static int count_lines(const char *s) { int n = 0; for (; s && *s; s++) n += *s == '\n'; return n; }

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s TMPDIR\n", argv[0]); return 2; }
    mkdir(argv[1], 0755);
    char path[600], bad[700], dir[600];
    snprintf(path, sizeof path, "%s/log.txt", argv[1]);

    /* an old log is replaced, and every line is in the file as soon as log_line returns (no close, no flush) */
    FILE *f = fopen(path, "wb"); if (f) { fputs("old run\nold run\n", f); fclose(f); }
    CHECK(log_start(path, "build test-123") == 0, "log_start: %s", log_status());
    char *s = slurp(path);
    CHECK(s && count_lines(s) == 1 && strstr(s, "build test-123") && !strstr(s, "old run"), "first line replaces old log: '%s'", s);
    log_line("data: pak %s (%d files)", "x/main.pak", 5157);
    s = slurp(path);
    CHECK(s && count_lines(s) == 2 && strstr(s, "data: pak x/main.pak (5157 files)\n"), "line on disk right away: '%s'", s);
    CHECK(s && s[0] == '[' && strstr(s, "] build test-123\n"), "time prefix: '%s'", s);

    /* printf-style output in pieces becomes whole lines */
    log_printf("files=%d ", 621);
    s = slurp(path);
    CHECK(s && count_lines(s) == 2, "partial line not written yet");
    log_printf("loaded=%d\nheap: %d KB\n", 621, 3600);
    s = slurp(path);
    CHECK(s && count_lines(s) == 4 && strstr(s, "] files=621 loaded=621\n") && strstr(s, "] heap: 3600 KB\n"), "joined lines: '%s'", s);

    /* a very long line is cut, not lost */
    char longmsg[3000]; memset(longmsg, 'x', sizeof longmsg - 1); longmsg[sizeof longmsg - 1] = 0;
    log_line("%s", longmsg);
    s = slurp(path);
    CHECK(s && count_lines(s) == 5, "long line kept (cut): %d lines", count_lines(s));
    CHECK(log_ok() && strstr(log_status(), " OK (5 lines,"), "status: %s", log_status());

    /* the size check uses the real file: bytes we wrote == size on disk */
    struct stat st; stat(path, &st);
    CHECK(strstr(log_status(), "bytes)") && atoll(strstr(log_status(), "lines, ") + 7) == (long long)st.st_size,
          "status byte count matches the file (%lld): %s", (long long)st.st_size, log_status());

    /* buffered mode: nothing on disk until a flush; one write per flush; flush time is logged; the size check still holds */
    CHECK(log_start(path, "buffered run") == 0, "restart");
    log_set_buffered(3600);
    log_line("one"); log_line("two");
    s = slurp(path);
    CHECK(s && count_lines(s) == 1 && log_pending() == 2, "buffered lines are not on disk yet: %d lines, %d pending", count_lines(s), log_pending());
    log_tick();
    CHECK(log_pending() == 2, "tick before the interval does not flush");
    log_flush("test");
    s = slurp(path);
    CHECK(s && count_lines(s) == 3 && strstr(s, "] two\n") && log_ok() && log_pending() == 1 && log_flush_count() == 1,
          "flushed: %d lines, pending %d: '%s'", count_lines(s), log_pending(), s);
    log_flush("again");
    s = slurp(path);
    CHECK(s && strstr(s, "log flush (test): 2 lines,") && count_lines(s) == 4 && log_ok(), "flush report is written by the next flush: '%s'", s);
    log_set_buffered(0);                                  /* back to one write per line */
    log_line("direct");
    s = slurp(path);
    CHECK(s && strstr(s, "] direct\n") && log_ok(), "unbuffered again");
    CHECK(log_spent() > 0, "log_spent counts time in log calls");
    log_set_buffered(0.0001);                              /* interval due: the tick flushes */
    log_line("timed");
    { struct timespec ts = {0, 5000000}; nanosleep(&ts, NULL); }
    log_tick();
    log_sync();
    s = slurp(path);
    CHECK(s && strstr(s, "] timed\n") && log_pending() <= 1, "timer flush");
    /* a slow card: the timer flush returns at once, the write happens on the writer thread, the next tick does not wait for it */
    log_test_write_delay = 0.2;
    log_line("slow one");
    { struct timespec ts = {0, 5000000}; nanosleep(&ts, NULL); }
    double sp0 = log_spent();
    log_tick();
    double handoff = log_spent() - sp0;
    log_line("slow two");
    { struct timespec ts = {0, 5000000}; nanosleep(&ts, NULL); }
    log_tick();                                           /* the first write is still in flight: skipped, not waited for */
    double second = log_spent() - sp0 - handoff;
    s = slurp(path);
    CHECK(s && !strstr(s, "] slow one\n"), "slow card: nothing on disk yet while the writer sleeps");
    CHECK(handoff < 0.02 && second < 0.02, "slow card: the timer flushes cost the caller %.2f and %.2f ms, not the 200 ms write", handoff * 1000, second * 1000);
    log_sync();
    log_test_write_delay = 0;
    log_flush("after slow");
    s = slurp(path);
    CHECK(s && strstr(s, "] slow one\n") && strstr(s, "] slow two\n") && strstr(s, "(background thread)") && log_ok(), "slow card: every line landed, flush reports name the background thread");
    /* more than the buffer holds: flushed by itself, nothing lost */
    log_set_buffered(3600);
    for (int i = 0; i < 400; i++) log_line("fill %d %s", i, "................................................................................................");
    log_flush("end");
    s = NULL;
    { FILE *g = fopen(path, "rb"); int n = 0, c; while (g && (c = fgetc(g)) != EOF) n += c == '\n'; if (g) fclose(g);
      CHECK(n >= 400 + 6 && log_ok(), "400 lines through a full buffer: %d lines in file, %s", n, log_status()); }
    log_set_buffered(0);

    /* a log in a folder that does not exist: FAILED with the reason, nothing crashes */
    snprintf(bad, sizeof bad, "%s/no-such-dir/log.txt", argv[1]);
    CHECK(log_start(bad, "build x") != 0, "log_start in a missing folder fails");
    log_line("still running");
    CHECK(!log_ok() && strstr(log_status(), "FAILED") && strstr(log_status(), "fopen(create)") &&
          strstr(log_first_error(), "No such file"), "status: %s", log_status());

    /* the folder appears: the next line lands and says how many were lost */
    snprintf(dir, sizeof dir, "%s/no-such-dir", argv[1]);
    mkdir(dir, 0755);
    log_line("after mkdir");
    s = slurp(bad);
    CHECK(s && strstr(s, "] after mkdir\n") && strstr(s, "(log: 2 earlier write(s) failed, first error: fopen(create)"),
          "recovery note: '%s'", s);
    CHECK(!log_ok() && strstr(log_status(), "FAILED"), "status stays FAILED after a loss: %s", log_status());
    remove(bad); rmdir(dir);

    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

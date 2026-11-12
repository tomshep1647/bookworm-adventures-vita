/* applog.c - see applog.h */
#include "applog.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
static double now_s(void) { return (double)sceKernelGetProcessTimeWide() / 1e6; }
/* write len bytes, truncating first if trunc; 0 or a message in err */
static int raw_write(const char *path, const char *buf, size_t len, int trunc, char *err, size_t errsz) {
    int flags = SCE_O_WRONLY | SCE_O_CREAT | (trunc ? SCE_O_TRUNC : SCE_O_APPEND);
    SceUID fd = sceIoOpen(path, flags, 0666);
    if (fd < 0) { snprintf(err, errsz, "sceIoOpen(%s) = 0x%08X", trunc ? "create" : "append", (unsigned)fd); return -1; }
    int w = sceIoWrite(fd, buf, len);
    int c = sceIoClose(fd);
    if (w < 0) { snprintf(err, errsz, "sceIoWrite = 0x%08X", (unsigned)w); return -1; }
    if ((size_t)w != len) { snprintf(err, errsz, "sceIoWrite wrote %d of %u bytes", w, (unsigned)len); return -1; }
    if (c < 0) { snprintf(err, errsz, "sceIoClose = 0x%08X", (unsigned)c); return -1; }
    return 0;
}
static long long file_size(const char *path, char *err, size_t errsz) {
    SceIoStat st;
    memset(&st, 0, sizeof st);
    int r = sceIoGetstat(path, &st);
    if (r < 0) { snprintf(err, errsz, "sceIoGetstat = 0x%08X", (unsigned)r); return -1; }
    return (long long)st.st_size;
}
#else
#include <errno.h>
#include <sys/stat.h>
#include <time.h>
static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}
static int raw_write(const char *path, const char *buf, size_t len, int trunc, char *err, size_t errsz) {
    FILE *f = fopen(path, trunc ? "wb" : "ab");
    if (!f) { snprintf(err, errsz, "fopen(%s): %s", trunc ? "create" : "append", strerror(errno)); return -1; }
    size_t w = fwrite(buf, 1, len, f);
    int c = fclose(f);
    if (w != len) { snprintf(err, errsz, "fwrite wrote %u of %u bytes", (unsigned)w, (unsigned)len); return -1; }
    if (c != 0) { snprintf(err, errsz, "fclose: %s", strerror(errno)); return -1; }
    return 0;
}
static long long file_size(const char *path, char *err, size_t errsz) {
    struct stat st;
    if (stat(path, &st) != 0) { snprintf(err, errsz, "stat: %s", strerror(errno)); return -1; }
    return (long long)st.st_size;
}
#endif

static char g_path[256];
static double g_t0;
static int g_started, g_lines, g_failed, g_noted;   /* g_noted: failures already reported in the file */
static long long g_bytes;          /* bytes we expect in the file */
static char g_err[200];            /* first failure */
static char g_status[600];
static char g_pending[512];        /* log_printf: text before the next '\n' */
static size_t g_plen;

static void fail(const char *what) {
    g_failed++;
    if (!g_err[0]) snprintf(g_err, sizeof g_err, "%s", what);
}

/* write one finished line (with '\n') and check the size the card reports */
static void emit(const char *line, size_t len, int trunc) {
    char e[160];
    if (raw_write(g_path, line, len, trunc, e, sizeof e) != 0) { fail(e); return; }
    if (trunc) g_bytes = 0;
    g_bytes += (long long)len;
    g_lines++;
    long long sz = file_size(g_path, e, sizeof e);
    if (sz < 0) fail(e);
    else if (sz != g_bytes) {
        char m[160];
        snprintf(m, sizeof m, "file is %lld bytes after writing %lld", sz, g_bytes);
        fail(m);
        g_bytes = sz;   /* report each mismatch once, not on every later line */
    }
}

/* buffered mode (log_set_buffered): lines collect in RAM and go out in one write; see applog.h */
#define BUFCAP 32768
static char g_buf[BUFCAP];
static size_t g_blen;
static int g_blines, g_buffered;
static double g_interval, g_last_flush, g_spent;      /* g_spent: total seconds inside log calls */
static unsigned long g_nflush;
static double g_flush_sum, g_flush_worst;
static int g_in_flush;

static void flush_now(const char *why) {
    if (g_blen == 0 || g_in_flush) return;
    g_in_flush = 1;
    double t0 = now_s();
    size_t len = g_blen; int lines = g_blines;
    g_blen = 0; g_blines = 0;
    char e[160];
    if (raw_write(g_path, g_buf, len, 0, e, sizeof e) != 0) { fail(e); g_in_flush = 0; return; }
    g_bytes += (long long)len;
    g_lines += lines;
    long long sz = file_size(g_path, e, sizeof e);
    if (sz < 0) fail(e);
    else if (sz != g_bytes) {
        char m[160];
        snprintf(m, sizeof m, "file is %lld bytes after writing %lld", sz, g_bytes);
        fail(m);
        g_bytes = sz;
    }
    double dt = now_s() - t0;
    g_nflush++; g_flush_sum += dt; if (dt > g_flush_worst) g_flush_worst = dt;
    g_last_flush = now_s();
    g_in_flush = 0;
    /* the report goes into the buffer, so it is written with the next flush */
    char rep[160];
    int n = snprintf(rep, sizeof rep, "[%8.3f] log flush (%s): %d lines, %lu bytes in %.2f ms\n", g_last_flush - g_t0, why, lines, (unsigned long)len, dt * 1000);
    if (n > 0 && g_blen + (size_t)n < BUFCAP) { memcpy(g_buf + g_blen, rep, (size_t)n); g_blen += (size_t)n; g_blines++; }
}

static void vline(const char *fmt, va_list ap, int trunc) {
    char buf[1024];
    int n = snprintf(buf, sizeof buf, "[%8.3f] ", now_s() - g_t0);
    if (n < 0) n = 0;
    int m = vsnprintf(buf + n, sizeof buf - (size_t)n - 1, fmt, ap);
    if (m < 0) m = 0;
    size_t len = (size_t)n + (size_t)m;
    if (len > sizeof buf - 2) len = sizeof buf - 2;   /* long lines are cut, never dropped */
    buf[len++] = '\n';
    buf[len] = 0;
    if (g_buffered && !trunc) {
        if (g_blen + len >= BUFCAP) flush_now("buffer full");
        if (g_blen + len < BUFCAP) { memcpy(g_buf + g_blen, buf, len); g_blen += len; g_blines++; }
        /* errors go to the card at once: a crash right after them must not lose them */
        if (strstr(buf, "FAIL") || strstr(buf, "failed") || strstr(buf, "error")) flush_now("error line");
        return;
    }
    emit(buf, len, trunc);
}

static void wline(int trunc, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vline(fmt, ap, trunc);
    va_end(ap);
}

int log_start(const char *path, const char *first_line) {
    snprintf(g_path, sizeof g_path, "%s", path);
    g_t0 = now_s();
    g_started = 1;
    g_lines = g_failed = g_noted = 0;
    g_bytes = 0;
    g_err[0] = 0;
    g_plen = 0;
    g_buffered = 0; g_blen = 0; g_blines = 0; g_spent = 0; g_nflush = 0; g_flush_sum = g_flush_worst = 0; g_last_flush = g_t0;
    wline(1, "%s", first_line);
    return g_failed ? -1 : 0;
}

void log_line(const char *fmt, ...) {
    if (!g_started) return;
    double ts = now_s();
    va_list ap;
    va_start(ap, fmt);
    vline(fmt, ap, 0);
    va_end(ap);
    /* the first line that lands after failures says what was lost, so the file explains its own gaps */
    if (g_failed > g_noted && g_lines > 0) {
        int lost = g_failed - g_noted;
        g_noted = g_failed;
        wline(0, "(log: %d earlier write(s) failed, first error: %s)", lost, g_err);
        g_noted = g_failed;
    }
    g_spent += now_s() - ts;
}

void log_set_buffered(double interval_s) {
    if (!g_started) return;
    if (interval_s <= 0) { log_flush("unbuffered"); g_buffered = 0; return; }
    g_buffered = 1; g_interval = interval_s; g_last_flush = now_s();
}
void log_flush(const char *why) {
    if (!g_started) return;
    double ts = now_s();
    flush_now(why ? why : "requested");
    g_spent += now_s() - ts;
}
void log_tick(void) {
    if (g_buffered && now_s() - g_last_flush >= g_interval) log_flush("timer");
}
double log_spent(void) { return g_spent; }
unsigned long log_flush_count(void) { return g_nflush; }
double log_flush_worst(void) { return g_flush_worst; }

int log_printf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return n;
    size_t len = (size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1;
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n' || g_plen == sizeof g_pending - 1) {
            g_pending[g_plen] = 0;
            log_line("%s", g_pending);
            g_plen = 0;
            if (buf[i] == '\n') continue;
        }
        g_pending[g_plen++] = buf[i];
    }
    return n;
}

double log_now(void) { return now_s() - g_t0; }
int log_ok(void) { return g_started && g_failed == 0 && g_lines > 0; }
int log_pending(void) { return g_blines; }
const char *log_first_error(void) { return g_err; }

const char *log_status(void) {
    if (!g_started) snprintf(g_status, sizeof g_status, "log: not started");
    else if (log_ok())
        snprintf(g_status, sizeof g_status, "log %s OK (%d lines, %lld bytes)", g_path, g_lines, g_bytes);
    else
        snprintf(g_status, sizeof g_status, "log %s FAILED: %s (%d failed, %d ok)", g_path, g_err, g_failed, g_lines);
    return g_status;
}

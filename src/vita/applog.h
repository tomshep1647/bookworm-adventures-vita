/* applog.h - crash-safe line logger for the Vita test app (also builds on PC, see tests/logtest.c).
 *
 * Every line is written with its own open / write / close, so a line that was logged is on the card even if the app
 * crashes or is killed right after. Only one handle to the log is ever open. On the Vita this goes straight to
 * sceIoOpen/sceIoWrite/sceIoClose (no newlib stdio, no buffering); on PC it uses fopen("ab").
 * After each line the file size is checked against the bytes written so far, so "log OK" on screen means the
 * card reported the expected size, not just that the calls returned without error.
 */
#ifndef APPLOG_H
#define APPLOG_H

/* Start a new log at path (the old one is replaced) and write the first line. Returns 0 if that line landed. */
int log_start(const char *path, const char *first_line);
/* Append one line (a '\n' is added). Prefixed with the time since log_start in seconds. */
void log_line(const char *fmt, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;
/* printf replacement for code that prints partial lines (vmtest): text is collected until '\n', then logged. */
int log_printf(const char *fmt, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;
double log_now(void);              /* seconds since log_start (the log's clock) */
int log_ok(void);                  /* 1 while every write so far landed with the expected file size */
const char *log_status(void);      /* one line for the screen, e.g. "log ux0:data/bookworm/log.txt OK (12 lines, 845 bytes)" */
const char *log_first_error(void); /* first failure (open/write/size), "" if none */

#endif

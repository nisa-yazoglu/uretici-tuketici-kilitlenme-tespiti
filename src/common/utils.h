#ifndef UTILS_H
#define UTILS_H

#include <stdatomic.h>
#include <stdint.h>

#define NS_PER_MS 1000000LL
#define NS_PER_S  1000000000LL

typedef enum { LOG_DETAY, LOG_ONEMLI } LogLevel;

int64_t now_ns(void);

struct timespec;
void deadline_after_ms(struct timespec *ts, int clock_id, long ms);

void sleep_ms(long ms, const atomic_bool *stop);

int  log_open(const char *path, int quiet_console);
void log_close(void);
void log_event(LogLevel level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif

/*
 * utils.h - Ortak yardımcı işlevler: zaman, uyku ve loglama.
 */
#ifndef UTILS_H
#define UTILS_H

#include <stdatomic.h>
#include <stdint.h>

#define NS_PER_MS 1000000LL
#define NS_PER_S  1000000000LL

/* Log satırlarının önem düzeyi: DETAY yalnızca log dosyasına (ve sessiz
 * kip kapalıysa ekrana), ONEMLI her zaman her iki hedefe yazılır. */
typedef enum { LOG_DETAY, LOG_ONEMLI } LogLevel;

/* Monotonik saatten nanosaniye cinsinden zaman (sistem saati değişse de geri gitmez). */
int64_t now_ns(void);

/* CLOCK_REALTIME / CLOCK_MONOTONIC için "şimdi + ms" mutlak zamanını üretir. */
struct timespec;
void deadline_after_ms(struct timespec *ts, int clock_id, long ms);

/* ms kadar uyur. Uzun uykuları parçalara bölerek *stop bayrağını izler;
 * böylece program kapanırken uzun aralıklı iş parçacıkları beklenmez. */
void sleep_ms(long ms, const atomic_bool *stop);

/* Loglama. path NULL ise dosyaya yazılmaz. Başarısızlıkta -1 döner. */
int  log_open(const char *path, int quiet_console);
void log_close(void);
void log_event(LogLevel level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif

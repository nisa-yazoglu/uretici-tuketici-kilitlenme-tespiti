/*
 * utils.c - Zaman, uyku ve loglama işlevlerinin gerçekleştirimi.
 */
#include "utils.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

/* Kapanış isteğinin en geç bu kadar sürede fark edilmesi hedeflenir. */
#define SLEEP_SLICE_MS 100

static FILE *log_file = NULL;
static int log_quiet = 0;
static int64_t log_start_ns = 0;

/* Satırların birbirine karışmasını önler. Bu kilit "yaprak" kilittir: tutulurken
 * başka hiçbir kilit alınmaz, dolayısıyla kilitlenmeye katılamaz. */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
}

void deadline_after_ms(struct timespec *ts, int clock_id, long ms)
{
    clock_gettime((clockid_t)clock_id, ts);
    ts->tv_sec += ms / 1000;
    ts->tv_nsec += (ms % 1000) * NS_PER_MS;
    if (ts->tv_nsec >= NS_PER_S) {
        ts->tv_sec++;
        ts->tv_nsec -= NS_PER_S;
    }
}

void sleep_ms(long ms, const atomic_bool *stop)
{
    /* sleep() yalnızca saniye çözünürlüğündedir; yapılandırma milisaniye
     * istediği için aynı ailenin nanosleep() çağrısı kullanılır. */
    while (ms > 0 && !(stop && atomic_load(stop))) {
        long part = ms > SLEEP_SLICE_MS ? SLEEP_SLICE_MS : ms;
        struct timespec req = { part / 1000, (part % 1000) * NS_PER_MS };
        while (nanosleep(&req, &req) == -1 && errno == EINTR)
            ; /* sinyalle bölünürse kalan süre kadar devam et */
        ms -= part;
    }
}

int log_open(const char *path, int quiet_console)
{
    log_quiet = quiet_console;
    log_start_ns = now_ns();
    if (path == NULL)
        return 0;
    log_file = fopen(path, "w");
    if (log_file == NULL)
        return -1;
    /* Büyük arabellek: disk erişiminin ölçümlere etkisini azaltır. */
    setvbuf(log_file, NULL, _IOFBF, 1 << 20);
    return 0;
}

void log_close(void)
{
    fflush(stdout);
    if (log_file) {
        fclose(log_file);
        log_file = NULL;
    }
}

void log_event(LogLevel level, const char *tag, const char *fmt, ...)
{
    int to_console = (level == LOG_ONEMLI) || !log_quiet;
    if (!to_console && log_file == NULL)
        return;

    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&log_mutex);
    /* Zaman damgası kilit içinde alınır: satır sırası ile zaman sırası aynı kalır. */
    double t = (double)(now_ns() - log_start_ns) / NS_PER_S;
    if (to_console)
        printf("[%10.4f] %-10s %s\n", t, tag, msg);
    if (log_file)
        fprintf(log_file, "[%10.4f] %-10s %s\n", t, tag, msg);
    pthread_mutex_unlock(&log_mutex);
}

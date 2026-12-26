/*
 * main.c - Programın giriş noktası: yapılandırmayı okur, iş parçacıklarını
 * başlatır, süre dolunca düzenli biçimde kapatır ve özet raporu üretir.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "buffer.h"
#include "common/utils.h"
#include "config.h"
#include "consumer.h"
#include "deadlock.h"
#include "metrics.h"
#include "producer.h"
#include "system.h"

/* Ctrl+C geldiğinde kurulur; ana döngü denetler. */
static atomic_bool interrupted = false;

static void on_signal(int sig)
{
    (void)sig;
    atomic_store(&interrupted, true);
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "Kullanım: %s [-s] [-l log_dosyası] [-c sonuc.csv] <yapılandırma>\n"
            "  -s  sessiz: ekrana yalnızca önemli olayları yaz (ayrıntılar log dosyasında)\n",
            prog);
}

static double cpu_seconds(void)
{
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) +
           (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
}

/* Süre dolana ya da Ctrl+C gelene kadar bekler. */
static void wait_for_end(const System *sys)
{
    int64_t end = sys->start_ns + sys->duration_s * NS_PER_S;
    for (int64_t left; (left = end - now_ns()) > 0 && !atomic_load(&interrupted);)
        sleep_ms(left > 50 * NS_PER_MS ? 50 : left / NS_PER_MS + 1, &interrupted);
}

static int run(System *sys, const char *label, const char *csv)
{
    int started = 0, status = 0;
    pthread_t monitor;

    pthread_mutex_init(&sys->registry, NULL);
    for (int i = 0; i < sys->buffer_count; i++)
        if (buffer_init(&sys->buffers[i]) != 0) {
            fprintf(stderr, "Tampon için bellek ayrılamadı\n");
            while (--i >= 0)
                buffer_destroy(&sys->buffers[i]);
            return -1;
        }

    sys->first_deadlock_s = -1;
    sys->start_ns = now_ns();
    double cpu0 = cpu_seconds();

    for (; started < sys->worker_count; started++) {
        Worker *w = &sys->workers[started];
        int rc = pthread_create(&w->thread, NULL,
                                w->role == ROLE_PRODUCER ? producer_main : consumer_main, w);
        if (rc != 0) {
            fprintf(stderr, "İş parçacığı oluşturulamadı (%s): %s\n", w->name, strerror(rc));
            status = -1;
            break;
        }
    }
    bool monitoring = false;
    if (status == 0) {
        int rc = pthread_create(&monitor, NULL, deadlock_monitor_main, sys);
        if (rc != 0) {
            fprintf(stderr, "İzleyici oluşturulamadı: %s\n", strerror(rc));
            status = -1;
        } else {
            monitoring = true;
            wait_for_end(sys);
        }
    }

    /* Önce izleyici durur: kapanış sırasındaki geçici beklemeler
     * kilitlenme sanılmasın. Sonra iş parçacıkları bırakılır. */
    if (monitoring) {
        atomic_store(&sys->monitor_stop, true);
        pthread_join(monitor, NULL);
    }
    sys->end_ns = now_ns();
    atomic_store(&sys->stop, true);
    for (int i = 0; i < started; i++)
        pthread_join(sys->workers[i].thread, NULL);
    double cpu = cpu_seconds() - cpu0;

    if (status == 0)
        status = metrics_report(sys, label, csv, cpu);
    for (int i = 0; i < sys->buffer_count; i++)
        buffer_destroy(&sys->buffers[i]);
    pthread_mutex_destroy(&sys->registry);
    return status;
}

int main(int argc, char **argv)
{
    const char *log_path = NULL, *csv = NULL;
    int quiet = 0, opt;

    while ((opt = getopt(argc, argv, "sl:c:")) != -1) {
        switch (opt) {
        case 's': quiet = 1; break;
        case 'l': log_path = optarg; break;
        case 'c': csv = optarg; break;
        default: usage(argv[0]); return EXIT_FAILURE;
        }
    }
    if (optind != argc - 1) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }

    System *sys = calloc(1, sizeof *sys);
    if (sys == NULL) {
        fprintf(stderr, "Bellek yetersiz\n");
        return EXIT_FAILURE;
    }
    if (config_load(argv[optind], sys) != 0) {
        free(sys);
        return EXIT_FAILURE;
    }
    if (log_open(log_path, quiet) != 0) {
        fprintf(stderr, "Log dosyası açılamadı: %s\n", log_path);
        free(sys);
        return EXIT_FAILURE;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Etiket: yapılandırma dosyasının uzantısız adı */
    const char *base = strrchr(argv[optind], '/');
    char label[64];
    snprintf(label, sizeof label, "%s", base ? base + 1 : argv[optind]);
    char *dot = strrchr(label, '.');
    if (dot)
        *dot = '\0';

    config_print(sys);
    int status = run(sys, label, csv);
    log_close();
    free(sys);
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

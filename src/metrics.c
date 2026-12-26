/*
 * metrics.c - Tüm iş parçacıkları bittikten sonra metrikleri hesaplar.
 *
 *  Verim           : sistemden çıkan (son tüketicinin aldığı) öğe / saniye
 *  Ort. bekleme    : iş parçacığının bir tampon işlemi başına kilit + koşul bekleme süresi
 *  Bloke süresi    : iş parçacığının toplam bekleme süresi (ve çalışma süresine oranı)
 *  Kilitlenme sık. : tespit edilen kilitlenme / dakika
 */
#include "metrics.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "common/utils.h"

static double ms(int64_t ns) { return (double)ns / NS_PER_MS; }
static double ratio(double a, double b) { return b > 0 ? a / b : 0; }

/* Rol başına toplamlar */
typedef struct { int n; uint64_t ops; int64_t blocked; } RoleSum;

int metrics_report(const System *sys, const char *label, const char *csv_path, double cpu_s)
{
    double elapsed = (double)(sys->end_ns - sys->start_ns) / NS_PER_S;
    uint64_t produced = 0, consumed = 0, moved = 0, dropped = 0, left = 0;
    uint64_t sum_in = 0, sum_out = 0, violations = 0, ops = 0;
    int64_t lock_wait = 0, data_wait = 0, space_wait = 0;
    unsigned long req = 0, cont = 0;
    RoleSum role[3] = { { 0, 0, 0 } };

    log_event(LOG_ONEMLI, "OZET", "================ SONUÇ: %s ================", label);
    log_event(LOG_ONEMLI, "OZET", "iş parç. | işlem  | kilit bek.(ms) | veri bek.(ms) | yer bek.(ms) | bloke %%");
    for (int i = 0; i < sys->worker_count; i++) {
        const Worker *w = &sys->workers[i];
        int64_t blocked = w->lock_wait_ns + w->data_wait_ns + w->space_wait_ns;
        produced += w->produced; consumed += w->consumed;
        moved += w->moved; dropped += w->dropped; ops += w->operations;
        sum_in += w->id_sum_in; sum_out += w->id_sum_out;
        lock_wait += w->lock_wait_ns; data_wait += w->data_wait_ns; space_wait += w->space_wait_ns;
        role[w->role].n++;
        role[w->role].ops += w->operations;
        role[w->role].blocked += blocked;
        log_event(LOG_ONEMLI, "OZET", "%-8s | %6lu | %14.1f | %13.1f | %12.1f | %6.1f", w->name,
                  (unsigned long)w->operations, ms(w->lock_wait_ns), ms(w->data_wait_ns),
                  ms(w->space_wait_ns), 100.0 * ratio(ms(blocked), elapsed * 1000));
    }
    int64_t blocked = lock_wait + data_wait + space_wait;

    bool balanced = true;
    double residence = 0, gets = 0, fill0 = 0;
    for (int i = 0; i < sys->buffer_count; i++) {
        const Buffer *b = &sys->buffers[i];
        int count = atomic_load(&b->count);
        double avg_fill = ratio(b->fill_integral, (double)(b->last_change_ns - sys->start_ns));
        balanced &= (b->puts - b->gets) == (uint64_t)count;
        violations += b->violations;
        left += (uint64_t)count;
        for (int k = 0; k < count; k++) /* tamponda kalan öğeler */
            sum_out += b->items[(b->head + k) % b->capacity].id;
        residence += ms(b->residence_ns); gets += (double)b->gets;
        unsigned long r = atomic_load(&b->lock_requests), c = atomic_load(&b->lock_contentions);
        req += r; cont += c;
        if (i == 0)
            fill0 = 100.0 * avg_fill / b->capacity;
        log_event(LOG_ONEMLI, "OZET", "tampon %s[%d]: ekleme=%lu çıkarma=%lu kalan=%d ort.doluluk=%.2f "
                  "ort.öğe bekleme=%.2f ms çekişme=%%%.2f (%lu/%lu)", b->name, b->capacity,
                  (unsigned long)b->puts, (unsigned long)b->gets, count, avg_fill,
                  ratio(ms(b->residence_ns), (double)b->gets), 100.0 * ratio((double)c, (double)r), c, r);
    }

    double throughput = consumed / elapsed;
    double avg_wait = ratio(ms(blocked), (double)ops);
    double blocked_pct = 100.0 * ratio(ms(blocked), elapsed * 1000 * sys->worker_count);
    double prod_pct = 100.0 * ratio(ms(role[0].blocked), elapsed * 1000 * role[0].n);
    double cons_pct = 100.0 * ratio(ms(role[1].blocked), elapsed * 1000 * role[1].n);
    double tran_pct = 100.0 * ratio(ms(role[2].blocked), elapsed * 1000 * role[2].n);
    double cpu_pct = 100.0 * cpu_s / elapsed;
    double per_min = sys->deadlocks * 60.0 / elapsed;
    double delay = ratio(ms(sys->detect_delay_ns), (double)sys->deadlocks);

    log_event(LOG_ONEMLI, "OZET", "süre=%.2f sn üretilen=%lu tüketilen=%lu aktarılan=%lu", elapsed,
              (unsigned long)produced, (unsigned long)consumed, (unsigned long)moved);
    log_event(LOG_ONEMLI, "OZET", "Verim (throughput)        : %.2f öğe/sn", throughput);
    log_event(LOG_ONEMLI, "OZET", "Ortalama bekleme süresi   : %.3f ms/işlem", avg_wait);
    log_event(LOG_ONEMLI, "OZET", "Bloke olma oranı          : %%%.1f (üretici %%%.1f, tüketici %%%.1f, aktarıcı %%%.1f)",
              blocked_pct, prod_pct, cons_pct, tran_pct);
    log_event(LOG_ONEMLI, "OZET", "CPU kullanımı             : %%%.2f (tek çekirdeğe göre)", cpu_pct);
    log_event(LOG_ONEMLI, "OZET", "Kilitlenme                : %lu adet, %.2f /dk, kurtarma=%lu, ort. tespit gecikmesi=%.1f ms",
              (unsigned long)sys->deadlocks, per_min, (unsigned long)sys->recoveries, delay);

    /* Doğrulama: her öğe tam olarak bir kez ya tüketildi, ya tamponda, ya da
     * kapanış anında bir aktarıcının elinde kaldı. */
    bool ok = balanced && violations == 0 && sum_in == sum_out &&
              produced == consumed + left + dropped;
    log_event(LOG_ONEMLI, "DOGRULAMA", "%lu üretilen = %lu tüketilen + %lu tamponda + %lu elde kalan; "
              "kimlik toplamları %s; dışlama ihlali=%lu -> %s", (unsigned long)produced,
              (unsigned long)consumed, (unsigned long)left, (unsigned long)dropped,
              sum_in == sum_out ? "eşit" : "FARKLI", (unsigned long)violations,
              ok ? "BAŞARILI" : "BAŞARISIZ");

    if (csv_path) {
        FILE *f = fopen(csv_path, "a");
        if (f == NULL) {
            fprintf(stderr, "CSV açılamadı: %s (%s)\n", csv_path, strerror(errno));
            return -1;
        }
        if (ftell(f) == 0)
            fprintf(f, "deney,sure_s,uretilen,tuketilen,aktarilan,verim,ort_bekleme_ms,bloke_yuzde,"
                       "uretici_bloke,tuketici_bloke,aktarici_bloke,kilit_bek_ms,veri_bek_ms,yer_bek_ms,"
                       "oge_bekleme_ms,ilk_tampon_doluluk,cekisme_yuzde,cpu_yuzde,kilitlenme,"
                       "kilitlenme_dk,ilk_kilitlenme_s,tespit_ms\n");
        fprintf(f, "%s,%.2f,%lu,%lu,%lu,%.2f,%.3f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.3f,%.1f,%.2f,%.2f,%lu,%.2f,%.3f,%.1f\n",
                label, elapsed, (unsigned long)produced, (unsigned long)consumed, (unsigned long)moved,
                throughput, avg_wait, blocked_pct, prod_pct, cons_pct, tran_pct, ms(lock_wait),
                ms(data_wait), ms(space_wait), ratio(residence, gets), fill0,
                100.0 * ratio((double)cont, (double)req), cpu_pct, (unsigned long)sys->deadlocks,
                per_min, sys->first_deadlock_s, delay);
        fclose(f);
    }
    return ok ? 0 : -1;
}

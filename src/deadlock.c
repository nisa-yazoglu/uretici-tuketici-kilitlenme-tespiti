/*
 * deadlock.c - Bekleme grafiği (Wait-for Graph) ile kilitlenme tespiti.
 *
 * Her izleme:n ms'de bir kayıt tablosunun tutarlı görüntüsü alınır ve graf
 * kurulur. Bloke bir iş parçacığından, onu uyandırabilecek olanlara kenar çizilir:
 *   - kilit bekleyen  -> kilidin sahibi
 *   - veri bekleyen   -> o tampona yazabilen TÜM iş parçacıkları
 *   - yer bekleyen    -> o tampondan okuyabilen TÜM iş parçacıkları
 *
 * Veri/yer beklemede adaylardan BİRİNİN ilerlemesi yeterlidir (VEYA modeli); bu
 * yüzden yalnızca "döngü var" demek yanlış alarm verir. Önce graf indirgenir:
 * ilerleyebilen her iş parçacığı ve ondan medet umabilen herkes "canlı" sayılır.
 * Geriye kalan küme gerçekten kilitlidir; döngüsel bekleme bu kümede aranır.
 */
#include "deadlock.h"

#include <stdio.h>
#include <string.h>

#include "common/utils.h"

#define BLOCK_WARN_MS 1000 /* bu süreden uzun bloke kalanlar bildirilir */

typedef struct {
    bool edge[MAX_WORKERS][MAX_WORKERS];
    bool dead[MAX_WORKERS];
    int  dead_count;
} Graph;

/* Yığını şişirmemek için statik; yalnızca izleyici iş parçacığı kullanır. */
static Graph graph;

/* Bir i -> j kenarı eklenebiliyorsa ekler (bitmiş olanlar kimseyi uyandıramaz). */
static void add_edge(const System *sys, int i, int j)
{
    if (i != j && sys->workers[j].state != ST_DONE)
        graph.edge[i][j] = true;
}

/* Bloke bir iş parçacığının kenarlarını ekler. Kendi başına ilerleyebilecekse
 * (kilit boşta ya da beklediği koşul zaten sağlanmış) true döner. */
static bool add_edges_of(const System *sys, const Worker *w)
{
    const Buffer *b = &sys->buffers[w->wait_buffer];
    int count = atomic_load(&b->count);
    bool satisfied = (w->state == ST_WAIT_LOCK) ||
                     (w->state == ST_WAIT_DATA && count > 0) ||
                     (w->state == ST_WAIT_SPACE && count < b->capacity);
    if (satisfied) { /* geriye yalnızca mutex'in alınması kaldı */
        if (b->owner == NO_ONE || b->owner == w->id)
            return true;
        add_edge(sys, w->id, b->owner);
        return false;
    }
    for (int j = 0; j < sys->worker_count; j++) {
        const Worker *o = &sys->workers[j];
        if (w->state == ST_WAIT_DATA ? o->out == b->id : o->in == b->id)
            add_edge(sys, w->id, j);
    }
    return false;
}

/* Grafı kurar ve indirger. registry tutulurken çağrılır. */
static void build_and_reduce(const System *sys)
{
    int n = sys->worker_count;
    memset(&graph, 0, sizeof graph);
    for (int i = 0; i < n; i++) {
        const Worker *w = &sys->workers[i];
        bool blocked = w->state != ST_RUNNING && w->state != ST_DONE;
        graph.dead[i] = blocked && !add_edges_of(sys, w);
    }
    /* Canlı bir komşusu olan bloke düğüm de canlıdır; değişim bitene dek yinele. */
    for (bool changed = true; changed;) {
        changed = false;
        for (int i = 0; i < n; i++)
            for (int j = 0; graph.dead[i] && j < n; j++)
                if (graph.edge[i][j] && !graph.dead[j]) {
                    graph.dead[i] = false;
                    changed = true;
                }
    }
    for (int i = 0; i < n; i++)
        graph.dead_count += graph.dead[i];
}

/* Kilitli kümede bir döngü bulur, düğümleri cycle[]'a yazar, uzunluğunu döner.
 * Kümedeki düğümlerin tüm kenarları yine kümeye gittiğinden, kenar izleyen
 * yürüyüş eninde sonunda ziyaret edilmiş bir düğüme döner. */
static int find_cycle(const System *sys, int *cycle)
{
    int n = sys->worker_count;
    for (int start = 0; start < n; start++) {
        if (!graph.dead[start])
            continue;
        int pos[MAX_WORKERS], path[MAX_WORKERS], len = 0, cur = start;
        for (int i = 0; i < n; i++)
            pos[i] = -1;
        while (cur != NO_ONE && pos[cur] < 0) {
            pos[cur] = len;
            path[len++] = cur;
            int next = NO_ONE;
            for (int j = 0; j < n && next == NO_ONE; j++)
                if (graph.edge[cur][j])
                    next = j;
            cur = next;
        }
        if (cur != NO_ONE) {
            int from = pos[cur];
            memcpy(cycle, path + from, (size_t)(len - from) * sizeof *cycle);
            return len - from;
        }
    }
    return 0; /* döngü yok: uyandıracak kimsesi kalmamış iş parçacıkları */
}

static const char *wait_text(State st)
{
    return st == ST_WAIT_LOCK ? "kilidini" : st == ST_WAIT_DATA ? "tamponunda veri" : "tamponunda yer";
}

/* snprintf ile taşmadan metin ekler. */
static void append(char *buf, size_t size, const char *a, const char *b, const char *c)
{
    size_t n = strlen(buf);
    snprintf(buf + n, size - n, "%s%s%s", a, b, c);
}

/* Bekleme grafiği döngüsünü, kaynak tahsislerini ve bloke kümeyi loglar. */
static void report_deadlock(const System *sys, const int *cycle, int len)
{
    char line[900] = "";
    log_event(LOG_ONEMLI, "KILITLENME", "*** KİLİTLENME #%lu TESPİT EDİLDİ: %d iş parçacığı bloke ***",
              (unsigned long)sys->deadlocks, graph.dead_count);

    for (int k = 0; k < len; k++) {
        const Worker *w = &sys->workers[cycle[k]];
        const Worker *next = &sys->workers[cycle[(k + 1) % len]];
        log_event(LOG_ONEMLI, "KILITLENME", "  döngüsel bekleme: %s --(%s%s %s bekliyor)--> %s", w->name,
                  w->state == ST_WAIT_LOCK ? "R_" : "", sys->buffers[w->wait_buffer].name,
                  wait_text(w->state), next->name);
    }
    if (len == 0)
        log_event(LOG_ONEMLI, "KILITLENME", "  döngü yok: bloke olanları uyandırabilecek iş parçacığı kalmadı");

    for (int b = 0; b < sys->buffer_count; b++) {
        const Buffer *buf = &sys->buffers[b];
        line[0] = '\0';
        for (int i = 0; i < sys->worker_count; i++)
            if (graph.dead[i] && sys->workers[i].wait_buffer == b)
                append(line, sizeof line, line[0] ? "," : "", sys->workers[i].name, "");
        log_event(LOG_ONEMLI, "KILITLENME", "  kaynak R_%s: sahibi=%s, bekleyenler={%s}, doluluk=%d/%d",
                  buf->name, buf->owner == NO_ONE ? "yok" : sys->workers[buf->owner].name, line,
                  atomic_load(&buf->count), buf->capacity);
    }
}

/* Döngüde, elinde kilit tutup kilit bekleyenlerden daha önce en az kurban
 * edilmiş olanı seçer; böylece sürekli aynı iş parçacığı aç kalmaz (starvation). */
static int choose_victim(System *sys, const int *cycle, int len)
{
    int best = NO_ONE;
    for (int k = 0; k < len; k++) {
        Worker *w = &sys->workers[cycle[k]];
        bool holds = false;
        for (int b = 0; b < sys->buffer_count; b++)
            holds |= sys->buffers[b].owner == w->id;
        if (w->state == ST_WAIT_LOCK && holds &&
            (best == NO_ONE || w->times_chosen < sys->workers[best].times_chosen))
            best = w->id;
    }
    return best;
}

/* Uzun süredir bloke olan iş parçacıklarını (her bekleme için bir kez) bildirir. */
static void report_long_blocks(System *sys)
{
    int64_t now = now_ns();
    for (int i = 0; i < sys->worker_count; i++) {
        Worker *w = &sys->workers[i];
        if (w->state == ST_RUNNING || w->state == ST_DONE || w->block_reported)
            continue;
        int64_t ms = (now - w->wait_since_ns) / NS_PER_MS;
        if (ms >= BLOCK_WARN_MS) {
            w->block_reported = true;
            log_event(LOG_ONEMLI, "BLOKE", "%s, %lld ms'dir %s%s %s bekliyor", w->name, (long long)ms,
                      w->state == ST_WAIT_LOCK ? "R_" : "", sys->buffers[w->wait_buffer].name,
                      wait_text(w->state));
        }
    }
}

void *deadlock_monitor_main(void *arg)
{
    System *sys = arg;
    uint64_t last_signature = 0;

    while (!atomic_load(&sys->monitor_stop)) {
        sleep_ms(sys->monitor_ms, &sys->monitor_stop);

        /* Tarama boyunca hiçbir iş parçacığı durum değiştiremez: tutarlı görüntü. */
        pthread_mutex_lock(&sys->registry);
        report_long_blocks(sys);
        build_and_reduce(sys);
        if (graph.dead_count == 0) {
            last_signature = 0;
        } else {
            int cycle[MAX_WORKERS];
            int len = find_cycle(sys, cycle);

            /* Aynı kilitlenmeyi her taramada yeniden saymamak için imza:
             * döngüdekilerin (kimlik, bekleme numarası) çiftlerinin karması. */
            uint64_t signature = 1469598103934665603ULL;
            int64_t formed = 0;
            for (int k = 0; k < len; k++) {
                const Worker *w = &sys->workers[cycle[k]];
                signature = (signature ^ (uint64_t)w->id) * 1099511628211ULL;
                signature = (signature ^ w->wait_seq) * 1099511628211ULL;
                if (w->wait_since_ns > formed)
                    formed = w->wait_since_ns; /* döngüyü kapatan son bekleme */
            }
            if (signature != last_signature) {
                last_signature = signature;
                int64_t now = now_ns();
                sys->deadlocks++;
                if (len > 0)
                    sys->detect_delay_ns += now - formed;
                if (sys->first_deadlock_s < 0)
                    sys->first_deadlock_s = (double)(now - sys->start_ns) / NS_PER_S;
                report_deadlock(sys, cycle, len);

                int v = sys->recovery ? choose_victim(sys, cycle, len) : NO_ONE;
                if (v != NO_ONE) {
                    sys->recoveries++;
                    sys->workers[v].times_chosen++;
                    log_event(LOG_ONEMLI, "KURTARMA", "kurban seçildi: %s", sys->workers[v].name);
                    atomic_store(&sys->workers[v].victim, true);
                }
            }
        }
        pthread_mutex_unlock(&sys->registry);
    }
    return NULL;
}

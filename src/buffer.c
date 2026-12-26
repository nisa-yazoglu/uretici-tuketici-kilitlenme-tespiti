/*
 * buffer.c - Sınırlı tamponun ve izlenen kilidin gerçekleştirimi.
 *
 * Senkronizasyon kuralları:
 *  1) items/head/count ve istatistikler yalnızca b->mutex tutulurken değişir.
 *  2) Koşul değişkenleri daima "while (koşul sağlanmadı)" döngüsünde beklenir;
 *     böylece sahte uyanmalar (spurious wakeup) zararsızdır.
 *  3) Yardımcı kilitlerin sırası sabittir: tampon -> registry -> log. registry
 *     tutulurken tampon kilidi, log kilidi tutulurken hiçbir kilit istenmez;
 *     bu yüzden yardımcı kilitler bekleme döngüsüne giremez.
 */
#include "buffer.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "common/utils.h"

/* Bekleyenler en geç bu aralıkla kapanış/kurban bayraklarını denetler. */
#define WAIT_SLICE_MS 20

/* pthread hataları programlama hatasıdır; sessizce sürdürmek güvenli değildir. */
static void check(int rc, const char *what)
{
    if (rc != 0) {
        fprintf(stderr, "Ölümcül hata: %s: %s\n", what, strerror(rc));
        abort();
    }
}

int buffer_init(Buffer *b)
{
    b->items = calloc((size_t)b->capacity, sizeof *b->items);
    if (b->items == NULL)
        return -1;
    b->owner = NO_ONE;
    b->last_change_ns = now_ns();

    pthread_condattr_t attr;
    check(pthread_condattr_init(&attr), "condattr_init");
    check(pthread_condattr_setclock(&attr, CLOCK_MONOTONIC), "condattr_setclock");
    check(pthread_mutex_init(&b->mutex, NULL), "mutex_init");
    check(pthread_cond_init(&b->not_empty, &attr), "cond_init");
    check(pthread_cond_init(&b->not_full, &attr), "cond_init");
    pthread_condattr_destroy(&attr);
    return 0;
}

void buffer_destroy(Buffer *b)
{
    pthread_mutex_destroy(&b->mutex);
    pthread_cond_destroy(&b->not_empty);
    pthread_cond_destroy(&b->not_full);
    free(b->items);
    b->items = NULL;
}

bool buffer_is_full(const Buffer *b)  { return atomic_load(&b->count) == b->capacity; }
bool buffer_is_empty(const Buffer *b) { return atomic_load(&b->count) == 0; }

/* ---------------------------------------------------------------- kayıt --- */

/* İş parçacığının bekleme durumunu izleyicinin göreceği tabloya yazar. */
static void set_waiting(Worker *w, State st, const Buffer *b)
{
    pthread_mutex_lock(&w->sys->registry);
    w->state = st;
    w->wait_buffer = b->id;
    w->wait_since_ns = now_ns();
    w->wait_seq++;
    w->block_reported = false;
    pthread_mutex_unlock(&w->sys->registry);
}

/* İş parçacığını "çalışıyor" yapar; owned verilirse kilidin sahibi olarak yazar. */
static void set_running(Worker *w, Buffer *owned)
{
    pthread_mutex_lock(&w->sys->registry);
    w->state = ST_RUNNING;
    w->wait_buffer = NO_ONE;
    if (owned)
        owned->owner = w->id;
    pthread_mutex_unlock(&w->sys->registry);
}

/* Sahiplik kaydı mutex bırakılmadan ÖNCE silinir; böylece tabloda bir sahip
 * görünüyorsa kilit gerçekten o iş parçacığındadır (yanlış alarm oluşmaz). */
static void clear_owner(Worker *w, Buffer *b)
{
    pthread_mutex_lock(&w->sys->registry);
    b->owner = NO_ONE;
    pthread_mutex_unlock(&w->sys->registry);
}

/* ---------------------------------------------------------------- kilit --- */

Result buffer_lock(Buffer *b, Worker *w)
{
    atomic_fetch_add(&b->lock_requests, 1);
    int rc = pthread_mutex_trylock(&b->mutex);
    if (rc == EBUSY) {
        /* Kilit başkasında: kaynak çekişmesi. */
        atomic_fetch_add(&b->lock_contentions, 1);
        set_waiting(w, ST_WAIT_LOCK, b);
        int64_t t0 = now_ns();
        log_event(LOG_DETAY, "KILIT", "İş parçacığı %s, R_%s kilidini bekliyor", w->name, b->name);
        Result res = RES_OK;
        do {
            struct timespec until;
            deadline_after_ms(&until, CLOCK_REALTIME, WAIT_SLICE_MS);
            rc = pthread_mutex_timedlock(&b->mutex, &until);
            if (rc == ETIMEDOUT) {
                if (atomic_load(&w->victim))
                    res = RES_VICTIM;
                else if (atomic_load(&w->sys->stop))
                    res = RES_STOP;
            }
        } while (rc == ETIMEDOUT && res == RES_OK);
        w->lock_wait_ns += now_ns() - t0;
        if (res != RES_OK) {
            set_running(w, NULL);
            return res;
        }
    }
    check(rc, "mutex_lock");
    set_running(w, b);
    log_event(LOG_DETAY, "KILIT", "İş parçacığı %s, R_%s kilidini aldı", w->name, b->name);
    return RES_OK;
}

void buffer_unlock(Buffer *b, Worker *w)
{
    log_event(LOG_DETAY, "KILIT", "İş parçacığı %s, R_%s kilidini bıraktı", w->name, b->name);
    clear_owner(w, b);
    check(pthread_mutex_unlock(&b->mutex), "mutex_unlock");
}

/* ------------------------------------------------------------- bekleme --- */

/* Veri ve yer beklemenin ortak gövdesi. */
static Result wait_condition(Buffer *b, Worker *w, State st)
{
    bool (*blocked)(const Buffer *) = (st == ST_WAIT_DATA) ? buffer_is_empty : buffer_is_full;
    pthread_cond_t *cond = (st == ST_WAIT_DATA) ? &b->not_empty : &b->not_full;

    if (!blocked(b))
        return RES_OK;

    int64_t t0 = now_ns();
    Result res = RES_OK;
    log_event(LOG_DETAY, "BEKLEME", "%s, %s tamponu %s olduğu için bekliyor (R_%s bırakıldı)",
              w->name, b->name, st == ST_WAIT_DATA ? "boş" : "dolu", b->name);
    set_waiting(w, st, b);
    clear_owner(w, b); /* koşul değişkeni beklerken mutex'i bırakır */
    while (blocked(b)) {
        if (atomic_load(&w->sys->stop)) {
            res = RES_STOP;
            break;
        }
        struct timespec until;
        deadline_after_ms(&until, CLOCK_MONOTONIC, WAIT_SLICE_MS);
        int rc = pthread_cond_timedwait(cond, &b->mutex, &until);
        if (rc != ETIMEDOUT)
            check(rc, "cond_timedwait");
    }
    set_running(w, b); /* mutex yeniden bizde */
    log_event(LOG_DETAY, "KILIT", "İş parçacığı %s uyandı, R_%s kilidini yeniden aldı", w->name, b->name);

    int64_t waited = now_ns() - t0;
    if (st == ST_WAIT_DATA)
        w->data_wait_ns += waited;
    else
        w->space_wait_ns += waited;
    return res;
}

Result buffer_wait_data(Buffer *b, Worker *w)  { return wait_condition(b, w, ST_WAIT_DATA); }
Result buffer_wait_space(Buffer *b, Worker *w) { return wait_condition(b, w, ST_WAIT_SPACE); }

/* ------------------------------------------------------ kritik bölge --- */

/* Kritik bölge girişi/çıkışı: karşılıklı dışlamayı çalışma anında sınar ve
 * doluluk istatistiğini günceller. */
static void critical_enter(Buffer *b)
{
    if (++b->inside != 1)
        b->violations++;
    int64_t t = now_ns();
    b->fill_integral += (double)atomic_load(&b->count) * (double)(t - b->last_change_ns);
    b->last_change_ns = t;
}

static void critical_leave(Buffer *b) { b->inside--; }

void buffer_insert(Buffer *b, Worker *w, Item item)
{
    critical_enter(b);
    int n = atomic_load(&b->count);
    item.enqueued_ns = b->last_change_ns;
    b->items[(b->head + n) % b->capacity] = item;
    atomic_store(&b->count, ++n);
    b->puts++;
    if (n > b->max_count)
        b->max_count = n;
    w->operations++;
    critical_leave(b);
    check(pthread_cond_signal(&b->not_empty), "cond_signal");
}

Item buffer_remove(Buffer *b, Worker *w)
{
    critical_enter(b);
    Item item = b->items[b->head];
    b->head = (b->head + 1) % b->capacity;
    atomic_fetch_sub(&b->count, 1);
    b->gets++;
    b->residence_ns += b->last_change_ns - item.enqueued_ns;
    w->operations++;
    critical_leave(b);
    check(pthread_cond_signal(&b->not_full), "cond_signal");
    return item;
}

Result buffer_put(Buffer *b, Worker *w, Item item)
{
    Result r = buffer_lock(b, w);
    if (r != RES_OK)
        return r;
    r = buffer_wait_space(b, w);
    if (r == RES_OK) {
        buffer_insert(b, w, item);
        log_event(LOG_DETAY, w->role == ROLE_PRODUCER ? "URETIM" : "AKTARIM",
                  "%s, #%lu (değer=%d) öğesini %s tamponuna ekledi [%d/%d]", w->name,
                  (unsigned long)item.id, item.value, b->name, atomic_load(&b->count), b->capacity);
    }
    buffer_unlock(b, w);
    return r;
}

Result buffer_get(Buffer *b, Worker *w, Item *item)
{
    Result r = buffer_lock(b, w);
    if (r != RES_OK)
        return r;
    r = buffer_wait_data(b, w);
    if (r == RES_OK) {
        *item = buffer_remove(b, w);
        log_event(LOG_DETAY, "TUKETIM", "%s, #%lu (değer=%d) öğesini %s tamponundan aldı [%d/%d]",
                  w->name, (unsigned long)item->id, item->value, b->name,
                  atomic_load(&b->count), b->capacity);
    }
    buffer_unlock(b, w);
    return r;
}

#include "consumer.h"

#include "buffer.h"
#include "common/utils.h"

static void finish(Worker *w)
{
    pthread_mutex_lock(&w->sys->registry);
    w->state = ST_DONE;
    pthread_mutex_unlock(&w->sys->registry);
}

static Result transfer_safe(Worker *w)
{
    System *sys = w->sys;
    Item item;
    Result r = buffer_get(&sys->buffers[w->in], w, &item);
    if (r != RES_OK)
        return r;
    sleep_ms(w->interval_ms, &sys->stop);
    r = buffer_put(&sys->buffers[w->out], w, item);
    if (r == RES_OK) {
        w->moved++;
    } else {
        w->dropped++;
        w->id_sum_out += item.id;
    }
    return r;
}

static Result transfer_nested(Worker *w)
{
    System *sys = w->sys;
    Buffer *src = &sys->buffers[w->in], *dst = &sys->buffers[w->out];

    Result r = buffer_lock(src, w);
    if (r != RES_OK)
        return r;
    r = buffer_wait_data(src, w);
    if (r != RES_OK) {
        buffer_unlock(src, w);
        return r;
    }
    sleep_ms(sys->hold_ms, &sys->stop);

    r = buffer_lock(dst, w);
    if (r != RES_OK) {
        buffer_unlock(src, w);
        return r;
    }

    bool full = buffer_is_full(dst);
    if (!full) {
        Item item = buffer_remove(src, w);
        buffer_insert(dst, w, item);
        w->moved++;
        log_event(LOG_DETAY, "AKTARIM", "%s, #%lu (değer=%d) öğesini %s -> %s taşıdı", w->name,
                  (unsigned long)item.id, item.value, src->name, dst->name);
    }
    buffer_unlock(dst, w);
    buffer_unlock(src, w);

    if (full) {
        r = buffer_lock(dst, w);
        if (r == RES_OK) {
            r = buffer_wait_space(dst, w);
            buffer_unlock(dst, w);
        }
        return r;
    }
    sleep_ms(w->interval_ms, &sys->stop);
    return RES_OK;
}

static Result consume_one(Worker *w)
{
    Item item;
    Result r = buffer_get(&w->sys->buffers[w->in], w, &item);
    if (r != RES_OK)
        return r;
    w->consumed++;
    w->id_sum_out += item.id;
    sleep_ms(w->interval_ms, &w->sys->stop);
    return RES_OK;
}

void *consumer_main(void *arg)
{
    Worker *w = arg;
    System *sys = w->sys;

    while (!atomic_load(&sys->stop)) {
        Result r;
        if (w->role == ROLE_CONSUMER)
            r = consume_one(w);
        else if (sys->opposite_locks)
            r = transfer_nested(w);
        else
            r = transfer_safe(w);

        if (r == RES_STOP)
            break;
        if (r == RES_VICTIM) {
            w->aborted++;
            atomic_store(&w->victim, false);
            log_event(LOG_ONEMLI, "KURTARMA", "%s geri çekildi, kilidini bıraktı ve yeniden deneyecek",
                      w->name);
            sleep_ms(w->interval_ms, &sys->stop);
        }
    }
    finish(w);
    return NULL;
}

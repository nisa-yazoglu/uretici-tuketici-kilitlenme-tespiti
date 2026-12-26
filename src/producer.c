#include "producer.h"

#include <stdlib.h>
#include <time.h>

#include "buffer.h"
#include "common/utils.h"

void *producer_main(void *arg)
{
    Worker *w = arg;
    System *sys = w->sys;
    unsigned int seed = (unsigned int)time(NULL) ^ (unsigned int)(w->id * 7919);

    while (!atomic_load(&sys->stop)) {
        sleep_ms(w->interval_ms, &sys->stop);
        if (atomic_load(&sys->stop))
            break;

        Item item = { .id = atomic_fetch_add(&sys->next_id, 1) + 1,
                      .value = rand_r(&seed) % 1000 };
        if (buffer_put(&sys->buffers[w->out], w, item) != RES_OK)
            break;
        w->produced++;
        w->id_sum_in += item.id;
    }

    pthread_mutex_lock(&sys->registry);
    w->state = ST_DONE;
    pthread_mutex_unlock(&sys->registry);
    return NULL;
}

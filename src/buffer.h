#ifndef BUFFER_H
#define BUFFER_H

#include "system.h"

typedef enum {
    RES_OK = 0,
    RES_STOP,
    RES_VICTIM
} Result;

int  buffer_init(Buffer *b);
void buffer_destroy(Buffer *b);

bool buffer_is_full(const Buffer *b);
bool buffer_is_empty(const Buffer *b);

Result buffer_lock(Buffer *b, Worker *w);
void   buffer_unlock(Buffer *b, Worker *w);

Result buffer_wait_data(Buffer *b, Worker *w);
Result buffer_wait_space(Buffer *b, Worker *w);

void buffer_insert(Buffer *b, Worker *w, Item item);
Item buffer_remove(Buffer *b, Worker *w);

Result buffer_put(Buffer *b, Worker *w, Item item);
Result buffer_get(Buffer *b, Worker *w, Item *item);

#endif

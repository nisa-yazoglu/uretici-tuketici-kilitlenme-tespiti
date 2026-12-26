/*
 * buffer.h - Sınırlı tampon ve izlenen (tracked) kilit işlemleri.
 */
#ifndef BUFFER_H
#define BUFFER_H

#include "system.h"

/* İşlem sonuçları */
typedef enum {
    RES_OK = 0,
    RES_STOP,    /* program kapanıyor */
    RES_VICTIM   /* izleyici bu iş parçacığını kurban seçti */
} Result;

int  buffer_init(Buffer *b);
void buffer_destroy(Buffer *b);

/* Doluluk denetimleri. Kesin sonuç için çağıran tamponun kilidini tutmalıdır. */
bool buffer_is_full(const Buffer *b);
bool buffer_is_empty(const Buffer *b);

/* Kilidi alan/bırakan, durumu izleyiciye bildiren ve loglayan işlevler. */
Result buffer_lock(Buffer *b, Worker *w);
void   buffer_unlock(Buffer *b, Worker *w);

/* Kilit tutulurken çağrılır; veri/yer oluşana kadar bekler.
 * RES_OK dönerse koşul sağlanmıştır ve kilit hâlâ tutulmaktadır.
 * RES_STOP dönerse de kilit tutulmaktadır; çağıran bırakmalıdır. */
Result buffer_wait_data(Buffer *b, Worker *w);
Result buffer_wait_space(Buffer *b, Worker *w);

/* Kilit tutulurken ve koşul sağlanmışken tek öğe ekler/çıkarır. */
void buffer_insert(Buffer *b, Worker *w, Item item);
Item buffer_remove(Buffer *b, Worker *w);

/* Tam işlemler: kilitle + bekle + ekle/çıkar + bırak. */
Result buffer_put(Buffer *b, Worker *w, Item item);
Result buffer_get(Buffer *b, Worker *w, Item *item);

#endif

/*
 * system.h - Tüm modüllerin paylaştığı veri yapıları.
 */
#ifndef SYSTEM_H
#define SYSTEM_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#define MAX_BUFFERS 16
#define MAX_WORKERS 128
#define NAME_LEN    16
#define NO_ONE      (-1)

/* Tampondan geçen veri öğesi. */
typedef struct {
    uint64_t id;          /* sistem genelinde benzersiz kimlik (doğrulama için) */
    int      value;       /* üretilen tamsayı */
    int64_t  enqueued_ns; /* tampona son eklenme anı */
} Item;

/* Sınırlı tampon: dairesel dizi + bir mutex + iki koşul değişkeni. */
typedef struct {
    char name[NAME_LEN];
    int  id;
    int  capacity;
    Item *items;
    int  head;                 /* çıkarılacak sıradaki öğe */
    atomic_int count;          /* yalnızca mutex altında yazılır; izleyici okur */

    pthread_mutex_t mutex;     /* loglarda "R_<ad>" olarak geçer */
    pthread_cond_t  not_empty; /* tüketiciler burada bekler */
    pthread_cond_t  not_full;  /* üreticiler burada bekler */

    int owner;                 /* kilit sahibi iş parçacığı (kayıt mutex'i korur) */

    /* --- mutex altında güncellenen istatistikler --- */
    int      inside;           /* kritik bölgedeki iş parçacığı sayısı (hep <= 1 olmalı) */
    uint64_t violations;       /* karşılıklı dışlama ihlali sayısı (0 olmalı) */
    uint64_t puts, gets;
    int      max_count;
    int64_t  residence_ns;     /* öğelerin tamponda geçirdiği toplam süre */
    int64_t  last_change_ns;
    double   fill_integral;    /* doluluk x süre (ortalama doluluk için) */

    atomic_ulong lock_requests, lock_contentions;
} Buffer;

typedef enum { ROLE_PRODUCER, ROLE_CONSUMER, ROLE_TRANSFER } Role;

/* İzleyicinin gördüğü iş parçacığı durumu. */
typedef enum { ST_RUNNING, ST_WAIT_LOCK, ST_WAIT_DATA, ST_WAIT_SPACE, ST_DONE } State;

struct System;

typedef struct {
    char name[NAME_LEN];
    int  id;
    Role role;
    int  in, out;              /* tampon indisleri; yoksa NO_ONE */
    long interval_ms;          /* üretim aralığı / tüketim süresi; -1: verilmedi */
    pthread_t thread;
    struct System *sys;

    /* --- kayıt mutex'i ile korunan durum --- */
    State    state;
    int      wait_buffer;      /* beklenen tampon/kilit */
    int64_t  wait_since_ns;
    uint64_t wait_seq;         /* her yeni beklemede artar */
    bool     block_reported;
    uint64_t times_chosen;     /* kaç kez kurban seçildi */
    atomic_bool victim;        /* izleyici: "elindeki kilidi bırak" */

    /* --- yalnızca iş parçacığının kendisi yazar, join sonrası okunur --- */
    uint64_t produced, consumed, moved, dropped, aborted;
    uint64_t operations;       /* tamamlanan tampon işlemi sayısı */
    uint64_t id_sum_in, id_sum_out; /* kayıp/çift öğe denetimi */
    int64_t  lock_wait_ns, data_wait_ns, space_wait_ns;
} Worker;

typedef struct System {
    Buffer buffers[MAX_BUFFERS];
    int    buffer_count;
    Worker workers[MAX_WORKERS];
    int    worker_count;

    /* --- yapılandırma --- */
    long duration_s;
    bool opposite_locks;       /* kilit:zit  -> iç içe, zıt sıralı kilit alma */
    long hold_ms;              /* tut:n      -> ilk kilit elde iken çalışma süresi */
    bool recovery;             /* kurtarma:1 -> tespitten sonra kurban seç */
    long monitor_ms;           /* izleme:n   -> kilitlenme tarama aralığı */

    /* --- çalışma zamanı --- */
    atomic_bool  stop;
    atomic_ulong next_id;
    pthread_mutex_t registry;  /* state/owner tablosunu korur */
    int64_t start_ns, end_ns;

    /* --- izleyici sonuçları --- */
    uint64_t deadlocks, recoveries;
    double   first_deadlock_s; /* <0: hiç olmadı */
    int64_t  detect_delay_ns;  /* döngü oluşumu ile tespit arası toplam süre */
    atomic_bool monitor_stop;
} System;

#endif

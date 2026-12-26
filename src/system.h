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

typedef struct {
    uint64_t id;
    int      value;
    int64_t  enqueued_ns;
} Item;

typedef struct {
    char name[NAME_LEN];
    int  id;
    int  capacity;
    Item *items;
    int  head;
    atomic_int count;

    pthread_mutex_t mutex;
    pthread_cond_t  not_empty;
    pthread_cond_t  not_full;

    int owner;

    int      inside;
    uint64_t violations;
    uint64_t puts, gets;
    int      max_count;
    int64_t  residence_ns;
    int64_t  last_change_ns;
    double   fill_integral;

    atomic_ulong lock_requests, lock_contentions;
} Buffer;

typedef enum { ROLE_PRODUCER, ROLE_CONSUMER, ROLE_TRANSFER } Role;

typedef enum { ST_RUNNING, ST_WAIT_LOCK, ST_WAIT_DATA, ST_WAIT_SPACE, ST_DONE } State;

struct System;

typedef struct {
    char name[NAME_LEN];
    int  id;
    Role role;
    int  in, out;
    long interval_ms;
    pthread_t thread;
    struct System *sys;

    State    state;
    int      wait_buffer;
    int64_t  wait_since_ns;
    uint64_t wait_seq;
    bool     block_reported;
    uint64_t times_chosen;
    atomic_bool victim;

    uint64_t produced, consumed, moved, dropped, aborted;
    uint64_t operations;
    uint64_t id_sum_in, id_sum_out;
    int64_t  lock_wait_ns, data_wait_ns, space_wait_ns;
} Worker;

typedef struct System {
    Buffer buffers[MAX_BUFFERS];
    int    buffer_count;
    Worker workers[MAX_WORKERS];
    int    worker_count;

    long duration_s;
    bool opposite_locks;
    long hold_ms;
    bool recovery;
    long monitor_ms;

    atomic_bool  stop;
    atomic_ulong next_id;
    pthread_mutex_t registry;
    int64_t start_ns, end_ns;

    uint64_t deadlocks, recoveries;
    double   first_deadlock_s;
    int64_t  detect_delay_ns;
    atomic_bool monitor_stop;
} System;

#endif

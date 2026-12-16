#include "sft/pacer.h"
#include "sysdvr/log.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PACER_CAPACITY 32u
#define PACER_CATCH_UP_DEPTH 4u
#define PACER_CUSHION_FRAMES_X2 3u  /* 1.5 frames */
#define PACER_DEFAULT_INTERVAL_US 16667.0
#define PACER_MIN_INTERVAL_US 8000.0
#define PACER_MAX_INTERVAL_US 50000.0
#define PACER_RATE_WINDOW 64u

typedef struct pacer_frame {
    uint8_t *data;
    size_t size;
    uint64_t due_us;
} pacer_frame;

typedef struct pacer_stats {
    uint64_t frames;
    uint64_t buckets[7];  /* <5, 5-12, 12-20, 20-25, 25-33, 33-50, >=50 ms */
    uint64_t max_interval_us;
    uint64_t underflows;
    uint64_t catch_ups;
    unsigned max_depth;
} pacer_stats;

struct sft_pacer {
    sft_pacer_feed_fn feed;
    void *ctx;

    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t changed;

    pacer_frame queue[PACER_CAPACITY];
    unsigned head;
    unsigned count;
    bool feeding;
    bool stop;
    atomic_bool failed;

    double interval_us;
    uint64_t arrivals[PACER_RATE_WINDOW];
    unsigned arrival_count;
    unsigned arrival_next;
    uint64_t last_due_us;
    bool have_due;

    uint64_t last_feed_us;
    pacer_stats stats;
};

static uint64_t monotonic_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

static void sleep_until_us(uint64_t when_us)
{
    struct timespec ts = {
        .tv_sec = (time_t)(when_us / 1000000ULL),
        .tv_nsec = (long)(when_us % 1000000ULL) * 1000L,
    };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
    }
}

static void stats_add_interval(pacer_stats *s, uint64_t us)
{
    static const uint64_t edges[6] = { 5000, 12000, 20000, 25000, 33000, 50000 };
    unsigned b = 0;
    while (b < 6 && us >= edges[b]) ++b;
    ++s->buckets[b];
    if (us > s->max_interval_us) s->max_interval_us = us;
}

static void *pacer_main(void *arg)
{
    sft_pacer *p = arg;

    pthread_mutex_lock(&p->lock);
    while (!p->stop) {
        if (p->count == 0) {
            pthread_cond_wait(&p->changed, &p->lock);
            continue;
        }

        uint64_t due = p->queue[p->head].due_us;
        uint64_t now = monotonic_us();
        if (due > now) {
            pthread_mutex_unlock(&p->lock);
            sleep_until_us(due);
            pthread_mutex_lock(&p->lock);
            continue;
        }

        pacer_frame frame = p->queue[p->head];
        p->head = (p->head + 1u) % PACER_CAPACITY;
        --p->count;
        p->feeding = true;
        pthread_cond_broadcast(&p->changed);
        pthread_mutex_unlock(&p->lock);

        uint64_t fed = monotonic_us();
        bool ok = atomic_load(&p->failed) ? false : p->feed(p->ctx, frame.data, frame.size);
        free(frame.data);

        pthread_mutex_lock(&p->lock);
        if (!ok) atomic_store(&p->failed, true);
        if (p->last_feed_us) stats_add_interval(&p->stats, fed - p->last_feed_us);
        p->last_feed_us = fed;
        ++p->stats.frames;
        p->feeding = false;
        pthread_cond_broadcast(&p->changed);
    }
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

sft_pacer *sft_pacer_create(sft_pacer_feed_fn feed, void *ctx)
{
    sft_pacer *p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->feed = feed;
    p->ctx = ctx;
    p->interval_us = PACER_DEFAULT_INTERVAL_US;
    atomic_init(&p->failed, false);
    pthread_mutex_init(&p->lock, NULL);
    pthread_cond_init(&p->changed, NULL);
    if (pthread_create(&p->thread, NULL, pacer_main, p) != 0) {
        pthread_cond_destroy(&p->changed);
        pthread_mutex_destroy(&p->lock);
        free(p);
        return NULL;
    }
    return p;
}

bool sft_pacer_push(sft_pacer *p, const uint8_t *data, size_t size, uint64_t arrival_us)
{
    if (!p || atomic_load(&p->failed)) return false;

    uint8_t *copy = malloc(size);
    if (!copy) return false;
    memcpy(copy, data, size);

    pthread_mutex_lock(&p->lock);
    while (p->count == PACER_CAPACITY && !p->stop) {
        pthread_cond_wait(&p->changed, &p->lock);
    }
    if (p->stop) {
        pthread_mutex_unlock(&p->lock);
        free(copy);
        return false;
    }

    /* Source frame rate over the last ~1 s of arrivals: jitter averages out,
     * and the pacer follows the console within a second when a game dips. */
    if (p->arrival_count == PACER_RATE_WINDOW) {
        uint64_t oldest = p->arrivals[p->arrival_next];
        double interval = (double)(arrival_us - oldest) / (double)PACER_RATE_WINDOW;
        if (interval < PACER_MIN_INTERVAL_US) interval = PACER_MIN_INTERVAL_US;
        if (interval > PACER_MAX_INTERVAL_US) interval = PACER_MAX_INTERVAL_US;
        p->interval_us = interval;
    } else {
        ++p->arrival_count;
    }
    p->arrivals[p->arrival_next] = arrival_us;
    p->arrival_next = (p->arrival_next + 1u) % PACER_RATE_WINDOW;

    uint64_t interval = (uint64_t)p->interval_us;
    uint64_t due;
    if (!p->have_due || (p->count == 0 && !p->feeding && p->last_due_us + interval < arrival_us)) {
        /* Start, or the queue ran dry: rebuild the cushion. */
        if (p->have_due) ++p->stats.underflows;
        due = arrival_us + interval * PACER_CUSHION_FRAMES_X2 / 2u;
    } else if (p->count >= PACER_CATCH_UP_DEPTH) {
        /* Too far behind arrival: let this frame go right after the previous one. */
        ++p->stats.catch_ups;
        due = p->last_due_us;
    } else {
        due = p->last_due_us + interval;
    }
    p->have_due = true;
    p->last_due_us = due;

    unsigned tail = (p->head + p->count) % PACER_CAPACITY;
    p->queue[tail] = (pacer_frame){ .data = copy, .size = size, .due_us = due };
    ++p->count;
    if (p->count > p->stats.max_depth) p->stats.max_depth = p->count;
    pthread_cond_broadcast(&p->changed);
    pthread_mutex_unlock(&p->lock);
    return true;
}

void sft_pacer_flush(sft_pacer *p)
{
    if (!p) return;
    pthread_mutex_lock(&p->lock);
    while (p->count > 0) {
        free(p->queue[p->head].data);
        p->head = (p->head + 1u) % PACER_CAPACITY;
        --p->count;
    }
    while (p->feeding) pthread_cond_wait(&p->changed, &p->lock);
    p->have_due = false;
    p->arrival_count = 0;
    p->arrival_next = 0;
    p->last_feed_us = 0;
    pthread_cond_broadcast(&p->changed);
    pthread_mutex_unlock(&p->lock);
}

bool sft_pacer_failed(const sft_pacer *p)
{
    return p && atomic_load(&p->failed);
}

void sft_pacer_log_stats(sft_pacer *p)
{
    if (!p) return;
    pthread_mutex_lock(&p->lock);
    pacer_stats s = p->stats;
    unsigned depth = p->count;
    double interval = p->interval_us;
    memset(&p->stats, 0, sizeof(p->stats));
    pthread_mutex_unlock(&p->lock);

    LOGF("[pacer] out=%llu source_interval=%.2fms max=%.1fms "
         "<5=%llu 5-12=%llu 12-20=%llu 20-25=%llu 25-33=%llu 33-50=%llu >=50=%llu "
         "depth=%u max_depth=%u underflows=%llu catch_ups=%llu\n",
         (unsigned long long)s.frames, interval / 1000.0, (double)s.max_interval_us / 1000.0,
         (unsigned long long)s.buckets[0], (unsigned long long)s.buckets[1],
         (unsigned long long)s.buckets[2], (unsigned long long)s.buckets[3],
         (unsigned long long)s.buckets[4], (unsigned long long)s.buckets[5],
         (unsigned long long)s.buckets[6],
         depth, s.max_depth,
         (unsigned long long)s.underflows, (unsigned long long)s.catch_ups);
}

void sft_pacer_destroy(sft_pacer *p)
{
    if (!p) return;
    pthread_mutex_lock(&p->lock);
    p->stop = true;
    pthread_cond_broadcast(&p->changed);
    pthread_mutex_unlock(&p->lock);
    pthread_join(p->thread, NULL);
    while (p->count > 0) {
        free(p->queue[p->head].data);
        p->head = (p->head + 1u) % PACER_CAPACITY;
        --p->count;
    }
    pthread_cond_destroy(&p->changed);
    pthread_mutex_destroy(&p->lock);
    free(p);
}

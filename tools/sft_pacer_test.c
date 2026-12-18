#include "sft/pacer.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures = 0;

static void assert_case(int cond, const char *name)
{
    if (!cond) { fprintf(stderr, "FAIL: %s\n", name); failures++; }
}

static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

static void sleep_ms(long ms)
{
    struct timespec ts = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

typedef struct sink {
    unsigned count;
    unsigned last;
    int in_order;
    int fail_at;
} sink;

static bool feed(void *ctx, const uint8_t *data, size_t size)
{
    sink *s = ctx;
    unsigned id;
    if (size != sizeof(id)) return false;
    memcpy(&id, data, sizeof(id));
    if (s->count > 0 && id != s->last + 1u) s->in_order = 0;
    s->last = id;
    ++s->count;
    return s->fail_at < 0 || (int)id != s->fail_at;
}

static void push_jittered(sft_pacer *p, unsigned first, unsigned n, int expect_ok)
{
    for (unsigned i = 0; i < n; ++i) {
        unsigned id = first + i;
        sleep_ms(i % 3 == 0 ? 30 : 10);
        bool ok = sft_pacer_push(p, (const uint8_t *)&id, sizeof(id), now_us());
        if (expect_ok) assert_case(ok, "push accepted");
    }
}

int main(void)
{
    sink s = { .in_order = 1, .fail_at = -1 };
    sft_pacer *p = sft_pacer_create(feed, &s);
    assert_case(p != NULL, "pacer created");
    if (p == NULL) return 1;
    unsigned invalid_id = 0;
    assert_case(!sft_pacer_push(p, NULL, sizeof(invalid_id), now_us()), "null frame data rejected");
    assert_case(!sft_pacer_push(p, (const uint8_t *)&invalid_id, 0, now_us()), "empty frame rejected");

    push_jittered(p, 0, 60, 1);
    sleep_ms(300);
    sft_pacer_flush(p);  /* also orders the sink's writes before the reads below */
    assert_case(s.count == 60, "every frame fed, none dropped");
    assert_case(s.in_order, "frames fed in arrival order");

    for (unsigned id = 1000; id < 1010; ++id) {
        (void)sft_pacer_push(p, (const uint8_t *)&id, sizeof(id), now_us());
    }
    sft_pacer_flush(p);
    unsigned after_flush = s.count;
    sleep_ms(100);
    sft_pacer_flush(p);
    assert_case(s.count == after_flush, "flush drops queued frames");

    sft_pacer_destroy(p);

    sink f = { .in_order = 1, .fail_at = 2 };
    p = sft_pacer_create(feed, &f);
    assert_case(p != NULL, "failure-test pacer created");
    if (p == NULL) return 1;
    push_jittered(p, 0, 5, 0);
    sleep_ms(200);
    assert_case(sft_pacer_failed(p), "feed failure reported");
    unsigned id = 99;
    assert_case(!sft_pacer_push(p, (const uint8_t *)&id, sizeof(id), now_us()), "push refused after failure");
    sft_pacer_destroy(p);

    printf("Frame Tap pacer: %s\n", failures ? "FAILED" : "PASS");
    return failures ? 1 : 0;
}

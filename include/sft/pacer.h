#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Frame pacer for the Frame Tap video stream.
 *
 * Frames reach the TV unevenly (Switch capture timing plus Wi-Fi jitter).
 * Fed as they arrive, a late frame shows as a repeated frame on screen. The
 * pacer queues frames and hands them to the decoder at the source frame rate,
 * about 1.5 frames behind arrival. It never drops frames, since dropping an
 * H.264 reference frame would corrupt the picture: when the queue grows it
 * hands frames over sooner instead.
 */

typedef bool (*sft_pacer_feed_fn)(void *ctx, const uint8_t *data, size_t size);

typedef struct sft_pacer sft_pacer;

sft_pacer *sft_pacer_create(sft_pacer_feed_fn feed, void *ctx);

/* Copies the frame. Returns false if the copy fails or a feed has failed. */
bool sft_pacer_push(sft_pacer *pacer, const uint8_t *data, size_t size, uint64_t arrival_us);

/* Drops queued frames and waits for an in-flight feed to finish. */
void sft_pacer_flush(sft_pacer *pacer);

bool sft_pacer_failed(const sft_pacer *pacer);

/* Logs output pacing since the previous call. */
void sft_pacer_log_stats(sft_pacer *pacer);

void sft_pacer_destroy(sft_pacer *pacer);

#ifdef __cplusplus
}
#endif

#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* SFTR v2 console-age based presentation pacer. */
typedef bool (*sft_pacer_feed_fn)(void *ctx,const uint8_t *data,size_t size,uint64_t pts_us);
typedef struct sft_pacer sft_pacer;

sft_pacer *sft_pacer_create(sft_pacer_feed_fn feed,void *ctx);
bool sft_pacer_push(sft_pacer *pacer,const uint8_t *data,size_t size,
                    uint64_t arrival_us,uint32_t console_age_us,uint64_t pts_us);
void sft_pacer_flush(sft_pacer *pacer);
bool sft_pacer_failed(const sft_pacer *pacer);
void sft_pacer_log_stats(sft_pacer *pacer);
void sft_pacer_destroy(sft_pacer *pacer);

#ifdef __cplusplus
}
#endif

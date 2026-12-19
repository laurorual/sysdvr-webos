#pragma once

#include "sysdvr/ndl_media.h"

/*
 * libNDL_directmedia.so.1 exposes API 2 on webOS 5 and later and API 1 on
 * webOS 3.5 - 4.x, under the same SONAME. ndl_media.c picks one at runtime.
 */

typedef struct ndl_media_v2 ndl_media_v2;

ndl_media_v2 *ndl_media_v2_create(const char *app_id);
bool ndl_media_v2_open(ndl_media_v2 *player, int encoded_width, int encoded_height,
                       int audio_sample_rate, int audio_channels,
                       int display_width, int display_height);
bool ndl_media_v2_open_video_only(ndl_media_v2 *player, int encoded_width, int encoded_height,
                                  int display_width, int display_height);
ndl_feed_result ndl_media_v2_feed_video(ndl_media_v2 *player, const void *data, size_t size,
                                        uint64_t pts_us);
ndl_feed_result ndl_media_v2_feed_audio(ndl_media_v2 *player, const void *data, size_t size,
                                        uint64_t pts_us);
void ndl_media_v2_destroy(ndl_media_v2 *player);

typedef struct ndl_media_v1 ndl_media_v1;

ndl_media_v1 *ndl_media_v1_create(const char *app_id);
bool ndl_media_v1_open(ndl_media_v1 *player, int encoded_width, int encoded_height,
                       int audio_sample_rate, int audio_channels,
                       int display_width, int display_height);
bool ndl_media_v1_open_video_only(ndl_media_v1 *player, int encoded_width, int encoded_height,
                                  int display_width, int display_height);
ndl_feed_result ndl_media_v1_feed_video(ndl_media_v1 *player, const void *data, size_t size,
                                        uint64_t pts_us);
ndl_feed_result ndl_media_v1_feed_audio(ndl_media_v1 *player, const void *data, size_t size,
                                        uint64_t pts_us);
void ndl_media_v1_destroy(ndl_media_v1 *player);

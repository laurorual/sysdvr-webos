#include "ndl_media_backend.h"
#include "sysdvr/log.h"

#include <NDL_directmedia.h>

/* API 1 has separate DirectVideo / DirectAudio sinks, no shared Load/Unload
 * timeline and no PTS on feed calls. Missing from the webOS 5 library. */
#pragma weak NDL_DirectVideoOpen
#pragma weak NDL_DirectVideoClose
#pragma weak NDL_DirectAudioOpen
#pragma weak NDL_DirectAudioClose

#include <pthread.h>
#include <stdlib.h>

struct ndl_media_v1 {
    bool initialized;
    bool video_open;
    bool audio_open;
    pthread_mutex_t feed_lock;
};

static void resource_released(const char *type)
{
    LOGF("[ndl] resource released: %s\n", type ? type : "?");
}

ndl_media_v1 *ndl_media_v1_create(const char *app_id)
{
    ndl_media_v1 *p = calloc(1, sizeof(*p));
    if (!p) {
        return NULL;
    }
    if (pthread_mutex_init(&p->feed_lock, NULL) != 0) {
        free(p);
        return NULL;
    }

    if (NDL_DirectMediaInit(app_id, resource_released) != 0) {
        LOGF("[ndl] init failed: %s\n", NDL_DirectMediaGetError());
        pthread_mutex_destroy(&p->feed_lock);
        free(p);
        return NULL;
    }

    p->initialized = true;
    LOGF("[ndl] DirectMedia v1 initialized as %s\n", app_id);
    return p;
}

static void fit_video(int ew, int eh, int dw, int dh)
{
    int w = dw;
    int h = dw * eh / ew;
    if (h > dh) {
        h = dh;
        w = dh * ew / eh;
    }
    int x = (dw - w) / 2;
    int y = (dh - h) / 2;
    if (NDL_DirectVideoSetArea(x, y, w, h) != 0) {
        LOGF("[ndl] set-area warning: %s\n", NDL_DirectMediaGetError());
    }
    LOGF("[ndl] video area %d,%d %dx%d\n", x, y, w, h);
}

static bool open_video(ndl_media_v1 *p, int ew, int eh, int dw, int dh)
{
    NDL_DIRECTVIDEO_DATA_INFO_T info = {
        .width = ew,
        .height = eh,
        .source = NDL_DIRECTVIDEO_SRC_TYPE_H264,
    };
    LOGF("[ndl] opening H264 %dx%d\n", ew, eh);
    if (NDL_DirectVideoOpen(&info) != 0) {
        LOGF("[ndl] video open failed: %s\n", NDL_DirectMediaGetError());
        return false;
    }
    p->video_open = true;
    fit_video(ew, eh, dw, dh);
    return true;
}

static bool open_audio(ndl_media_v1 *p, int sample_rate, int channels)
{
    NDL_DIRECTAUDIO_DATA_INFO_T info = {
        .number_of_channel = (unsigned int)channels,
        .bit_per_sample = 16,
        .no_delay_mode = NDL_DIRECTAUDIO_NODELAY_MODE_DEFAULT,
        .channel = NDL_DIRECTAUDIO_CH_MAIN,
        .source = NDL_DIRECTAUDIO_SRC_TYPE_PCM,
        .frequency = NDL_DIRECTAUDIO_SAMPLING_FREQ_OF(sample_rate),
    };
    LOGF("[ndl] opening PCM S16LE %dch %dHz\n", channels, sample_rate);
    if (NDL_DirectAudioOpen(&info) != 0) {
        LOGF("[ndl] audio open failed: %s\n", NDL_DirectMediaGetError());
        return false;
    }
    p->audio_open = true;
    return true;
}

bool ndl_media_v1_open(
    ndl_media_v1 *p,
    int ew,
    int eh,
    int sample_rate,
    int channels,
    int dw,
    int dh)
{
    if (!p || !p->initialized) {
        return false;
    }
    return open_video(p, ew, eh, dw, dh) && open_audio(p, sample_rate, channels);
}

bool ndl_media_v1_open_video_only(
    ndl_media_v1 *p,
    int ew,
    int eh,
    int dw,
    int dh)
{
    if (!p || !p->initialized) {
        return false;
    }
    return open_video(p, ew, eh, dw, dh);
}

ndl_feed_result ndl_media_v1_feed_video(
    ndl_media_v1 *p,
    const void *data,
    size_t size,
    uint64_t pts_us)
{
    (void)pts_us;
    if (!p || !p->video_open || !data || size == 0) {
        return NDL_FEED_ERROR;
    }
    pthread_mutex_lock(&p->feed_lock);
    int rc = NDL_DirectVideoPlay((void *)data, (unsigned int)size);
    pthread_mutex_unlock(&p->feed_lock);
    return rc == 0 ? NDL_FEED_OK : NDL_FEED_RETRY;
}

ndl_feed_result ndl_media_v1_feed_audio(
    ndl_media_v1 *p,
    const void *data,
    size_t size,
    uint64_t pts_us)
{
    (void)pts_us;
    if (!p || !p->audio_open || !data || size == 0) {
        return NDL_FEED_ERROR;
    }
    pthread_mutex_lock(&p->feed_lock);
    int rc = NDL_DirectAudioPlay((void *)data, (unsigned int)size);
    pthread_mutex_unlock(&p->feed_lock);
    return rc == 0 ? NDL_FEED_OK : NDL_FEED_RETRY;
}

void ndl_media_v1_destroy(ndl_media_v1 *p)
{
    if (!p) {
        return;
    }
    if (p->video_open) {
        NDL_DirectVideoClose();
    }
    if (p->audio_open) {
        NDL_DirectAudioClose();
    }
    if (p->initialized) {
        NDL_DirectMediaQuit();
    }
    pthread_mutex_destroy(&p->feed_lock);
    free(p);
}

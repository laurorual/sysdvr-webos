#include "ndl_media_backend.h"
#include "sysdvr/log.h"

#include <dlfcn.h>
#include <stdlib.h>

struct ndl_media {
    ndl_media_v1 *v1;
    ndl_media_v2 *v2;
};

int ndl_media_api_version(void)
{
    static int version = 0;
    if (version == 0) {
        void *self = dlopen(NULL, RTLD_LAZY);
        version = self && dlsym(self, "NDL_DirectMediaLoad") ? 2 : 1;
        if (self) {
            dlclose(self);
        }
        LOGF("[ndl] DirectMedia API %d detected\n", version);
    }
    return version;
}

ndl_media *ndl_media_create(const char *app_id)
{
    ndl_media *p = calloc(1, sizeof(*p));
    if (!p) {
        return NULL;
    }
    if (ndl_media_api_version() == 2) {
        p->v2 = ndl_media_v2_create(app_id);
    } else {
        p->v1 = ndl_media_v1_create(app_id);
    }
    if (!p->v1 && !p->v2) {
        free(p);
        return NULL;
    }
    return p;
}

bool ndl_media_open(ndl_media *p, int ew, int eh, int sample_rate, int channels, int dw, int dh)
{
    if (!p) {
        return false;
    }
    return p->v2 ? ndl_media_v2_open(p->v2, ew, eh, sample_rate, channels, dw, dh)
                 : ndl_media_v1_open(p->v1, ew, eh, sample_rate, channels, dw, dh);
}

bool ndl_media_open_video_only(ndl_media *p, int ew, int eh, int dw, int dh)
{
    if (!p) {
        return false;
    }
    return p->v2 ? ndl_media_v2_open_video_only(p->v2, ew, eh, dw, dh)
                 : ndl_media_v1_open_video_only(p->v1, ew, eh, dw, dh);
}

ndl_feed_result ndl_media_feed_video(ndl_media *p, const void *data, size_t size, uint64_t pts_us)
{
    if (!p) {
        return NDL_FEED_ERROR;
    }
    return p->v2 ? ndl_media_v2_feed_video(p->v2, data, size, pts_us)
                 : ndl_media_v1_feed_video(p->v1, data, size, pts_us);
}

ndl_feed_result ndl_media_feed_audio(ndl_media *p, const void *data, size_t size, uint64_t pts_us)
{
    if (!p) {
        return NDL_FEED_ERROR;
    }
    return p->v2 ? ndl_media_v2_feed_audio(p->v2, data, size, pts_us)
                 : ndl_media_v1_feed_audio(p->v1, data, size, pts_us);
}

void ndl_media_destroy(ndl_media *p)
{
    if (!p) {
        return;
    }
    if (p->v2) {
        ndl_media_v2_destroy(p->v2);
    } else {
        ndl_media_v1_destroy(p->v1);
    }
    free(p);
}

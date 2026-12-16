/* SPDX-License-Identifier: AGPL-3.0-or-later */

#include <dlfcn.h>
#include <errno.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/system_properties.h>

#include "tg.h"
#include "tg_status.h"

TG_MOD("osd_live_view_before_loss");

enum {
    BACKGROUND_RECORDER = 1,
    GOGGLES_VIEW = 1,
    DISPLAY_WRITEBACK = 0,
    AIR_UNIT_CHANNEL = 1,
    PARAM_RESOLUTION = 1u << 5,
    PARAM_VIDEO_CHANNEL = 1u << 11,
    SOURCE_PARAMS = PARAM_RESOLUTION | PARAM_VIDEO_CHANNEL,
};

/* libMediaRecorderClient's parameter ABI on zv902, firmware 01.00.1600. */
struct recorder_params {
    uint32_t mask;
    uint32_t recorder_id;
    uint8_t reserved1[0x28 - 0x08];
    uint32_t width;
    uint32_t height;
    uint8_t reserved2[0x44 - 0x30];
    uint32_t video_channel;
    uint8_t reserved3[0x258 - 0x48];
};

_Static_assert(sizeof(struct recorder_params) == 0x258, "recorder parameter size");
_Static_assert(offsetof(struct recorder_params, recorder_id) == 0x04, "recorder ID offset");
_Static_assert(offsetof(struct recorder_params, width) == 0x28, "width offset");
_Static_assert(offsetof(struct recorder_params, height) == 0x2c, "height offset");
_Static_assert(offsetof(struct recorder_params, video_channel) == 0x44, "video channel offset");

typedef int (*start_fn)(void *, int);
typedef int (*get_params_fn)(void *, struct recorder_params *);
typedef int (*set_params_fn)(void *, const struct recorder_params *);
typedef int (*get_view_fn)(int *);

static _Atomic(const tg_host *) enabled_host;

static void write_status(const tg_host *host, const char *tone, const char *value,
                         const char *detail)
{
    char run[256], path[320], status[256];
    int len = host->path(TG_PATH_KIND_RUN, NULL, run, sizeof run);
    if (len <= 0 || (size_t)len >= sizeof run) return;
    len = snprintf(path, sizeof path, "%s/" TG_HOME_STATUS, run);
    if (len < 0 || (size_t)len >= sizeof path) return;

    len = tg_status_self(status, sizeof status);
    if (len <= 0 || (size_t)len >= sizeof status) return;
    int written = snprintf(status + len, sizeof status - (size_t)len,
                           "tone=%s\nvalue=%s\ndetail=%s\n", tone, value, detail);
    if (written >= 0 && (size_t)written < sizeof status - (size_t)len &&
        tg_status_store(path, status) < 0)
        TG_LOG(host, TG_WARN, "Could not publish OSD setting status");
}

__attribute__((visibility("default")))
int tg_mod_init(const tg_host *host)
{
    char product[PROP_VALUE_MAX], build[PROP_VALUE_MAX], setting[8];
    if (__system_property_get("ro.product.name", product) <= 0 ||
        strcmp(product, "e3t_zv902") != 0 ||
        __system_property_get("ro.build.version.incremental", build) <= 0 ||
        strcmp(build, "38460") != 0) {
        write_status(host, "amber", "Unsupported firmware", "Requires Goggles 3 build 38460");
        return 0;
    }

    if (host->cfg_get(NULL, "enabled", setting, sizeof setting) == 1 && setting[0] == '1') {
        atomic_store_explicit(&enabled_host, host, memory_order_release);
        write_status(host, "blue", "Enabled", "Requires Camera View Recording");
    } else {
        write_status(host, "grey", "Off", "Background video uses the stock source");
    }
    return 0;
}

__attribute__((visibility("default")))
int media_recorder_start(void *handle, int recorder_id)
{
    start_fn start = (start_fn)dlsym(RTLD_NEXT, "media_recorder_start");
    if (!start) return -ENOSYS;

    const tg_host *host = atomic_load_explicit(&enabled_host, memory_order_acquire);
    if (!host || !handle || recorder_id != BACKGROUND_RECORDER)
        return start(handle, recorder_id);

    get_view_fn get_view = (get_view_fn)dlsym(RTLD_DEFAULT, "media_service_get_stream_type");
    get_params_fn get = (get_params_fn)dlsym(RTLD_DEFAULT, "media_recorder_get_param");
    set_params_fn set = (set_params_fn)dlsym(RTLD_DEFAULT, "media_recorder_set_param");
    if (!get_view || !get || !set) {
        TG_LOG(host, TG_WARN, "Background recorder symbols unavailable");
        return start(handle, recorder_id);
    }

    int view = -1;
    if (get_view(&view) != 0 || view != GOGGLES_VIEW) return start(handle, recorder_id);

    struct recorder_params current = { .mask = SOURCE_PARAMS, .recorder_id = BACKGROUND_RECORDER };
    if (get(handle, &current) != 0 || !current.width || !current.height ||
        current.video_channel > AIR_UNIT_CHANNEL) {
        TG_LOG(host, TG_WARN, "Could not read background recorder source");
        return start(handle, recorder_id);
    }

    /* Keep the rollback payload limited to the fields owned by this mod. */
    const struct recorder_params fallback = {
        .mask = SOURCE_PARAMS, .recorder_id = BACKGROUND_RECORDER,
        .width = current.width, .height = current.height, .video_channel = current.video_channel,
    };
    const struct recorder_params osd = {
        .mask = SOURCE_PARAMS, .recorder_id = BACKGROUND_RECORDER,
        .width = 1920, .height = 1080, .video_channel = DISPLAY_WRITEBACK,
    };
    if (set(handle, &osd) != 0) {
        if (set(handle, &fallback) != 0)
            TG_LOG(host, TG_WARN, "Could not restore background recorder source");
        return start(handle, recorder_id);
    }

    int result = start(handle, recorder_id);
    if (result != 0) {
        if (set(handle, &fallback) == 0)
            return start(handle, recorder_id);
        TG_LOG(host, TG_WARN, "Could not restore background recorder source after start failed");
    }
    return result;
}

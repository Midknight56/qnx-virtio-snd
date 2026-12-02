#include "vsnd-status.h"

#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Use the system audio library without adding a link flag to the shared build. */
static int playback_clients(void *audio, uint32_t device, unsigned *clients, unsigned *total)
{
#define LOAD(name) __typeof__(&name) p_##name = (__typeof__(&name))dlsym(audio, #name)
    LOAD(snd_ctl_open);
    LOAD(snd_ctl_close);
    LOAD(snd_ctl_pcm_info);
    LOAD(snd_pcm_info_sizeof);
    LOAD(snd_pcm_info_set_device);
    LOAD(snd_pcm_info_set_stream);
    LOAD(snd_pcm_info_get_subdevices_count);
    LOAD(snd_pcm_info_get_subdevices_avail);
#undef LOAD
    if (!p_snd_ctl_open || !p_snd_ctl_close || !p_snd_ctl_pcm_info ||
        !p_snd_pcm_info_sizeof || !p_snd_pcm_info_set_device || !p_snd_pcm_info_set_stream ||
        !p_snd_pcm_info_get_subdevices_count || !p_snd_pcm_info_get_subdevices_avail)
        return ENOSYS;

    snd_pcm_info_t *info = calloc(1, p_snd_pcm_info_sizeof());
    if (!info)
        return ENOMEM;
    snd_ctl_t *ctl;
    int result = p_snd_ctl_open(&ctl, "hw:0", SND_CTL_READONLY);
    if (!result) {
        p_snd_pcm_info_set_device(info, device);
        p_snd_pcm_info_set_stream(info, SND_PCM_STREAM_PLAYBACK);
        result = p_snd_ctl_pcm_info(ctl, info);
        if (!result) {
            *total = p_snd_pcm_info_get_subdevices_count(info);
            unsigned available = p_snd_pcm_info_get_subdevices_avail(info);
            if (available <= *total)
                *clients = *total - available;
            else
                result = -EPROTO;
        }
        p_snd_ctl_close(ctl);
    }
    free(info);
    return -result;
}

int main(void)
{
    struct vsnd_playback_status status = { 0 };
    const char *path = "/dev/snd/controlC0";
    int fd = open(path, O_RDWR);
    if (fd == -1) {
        fprintf(stderr, "vsnd-info: %s: %s\n", path, strerror(errno));
        return 1;
    }
    int error = devctl(fd, VSND_GET_PLAYBACK, &status, sizeof status, NULL);
    close(fd);
    if (!error && (!status.formats || !status.rates ||
                   !status.min_rate || status.min_rate > status.max_rate ||
                   !status.min_channels || status.min_channels > status.max_channels))
        error = EPROTO;
    if (error) {
        fprintf(stderr, "vsnd-info: playback offer: %s\n", strerror(error));
        return 1;
    }

    void *audio = dlopen("libasound.so.5", RTLD_NOW | RTLD_LOCAL);
    if (!audio) {
        fprintf(stderr, "vsnd-info: %s\n", dlerror());
        return 1;
    }
    unsigned clients, total;
    error = playback_clients(audio, status.device, &clients, &total);
    dlclose(audio);
    if (error) {
        fprintf(stderr, "vsnd-info: playback clients: %s\n", strerror(error));
        return 1;
    }

    printf("vsnd-info 0.1 playback device=%" PRIu32 " channels=%" PRIu32 "..%" PRIu32
           " rates=%" PRIu32 "..%" PRIu32 " rate_mask=0x%" PRIx32
           " format_mask=0x%" PRIx64 " clients=%u slots=%u\n",
           status.device, status.min_channels, status.max_channels,
           status.min_rate, status.max_rate, status.rates, status.formats, clients, total);
    return 0;
}

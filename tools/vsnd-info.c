#include "vsnd-status.h"

#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* The versioned shared memory layout is also used by src/qnx/pcm_play.c. */
struct play_counters {
    _Atomic uint64_t sequence;
    _Atomic uint64_t submitted, ok, errors, dma, prepares, bytes;
    _Atomic uint64_t rate, period_bytes, period_frames, buffer_frames;
};

static void print_playback_counters(uint32_t device)
{
    char name[48];
    snprintf(name, sizeof name, "/vsnd-playback-v1-%" PRIu32, device);
    const int fd = shm_open(name, O_RDONLY, 0);
    if (fd == -1)
        return;
    struct stat st;
    const size_t bytes = sizeof(struct play_counters);
    const struct play_counters *c = MAP_FAILED;
    if (fstat(fd, &st) == 0 && st.st_size == (off_t)bytes)
        c = mmap(NULL, bytes, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (c == MAP_FAILED)
        return;

    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        const uint64_t sequence = c->sequence;
        if (sequence % 2)
            continue;
        const uint64_t submitted = c->submitted, ok = c->ok, errors = c->errors;
        const uint64_t dma = c->dma, prepares = c->prepares, submitted_bytes = c->bytes;
        const uint64_t rate = c->rate, period_bytes = c->period_bytes;
        const uint64_t period_frames = c->period_frames, buffer_frames = c->buffer_frames;
        /* Return and interrupt counters can move without a geometry update. */
        if (sequence != c->sequence || ok != c->ok || errors != c->errors || dma != c->dma)
            continue;
        printf("vsnd-info 0.1 counters submitted=%" PRIu64 " returned_ok=%" PRIu64
               " returned_error=%" PRIu64 " dma_interrupts=%" PRIu64
               " prepares=%" PRIu64 " bytes_submitted=%" PRIu64 " device_rate=%" PRIu64
               " period_bytes=%" PRIu64 " period_frames=%" PRIu64 " buffer_frames=%" PRIu64 "\n",
               submitted, ok, errors, dma, prepares, submitted_bytes, rate,
               period_bytes, period_frames, buffer_frames);
        break;
    }
    munmap((void *)c, bytes);
}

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
    print_playback_counters(status.device);
    return 0;
}

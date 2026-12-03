#include <alsa/asoundlib.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum { RATE = 22050, PERIOD = 126, BUFFER = 504 };

static int configure(snd_pcm_t *pcm)
{
    snd_pcm_hw_params_t *hw;
    snd_pcm_sw_params_t *sw;
    snd_pcm_uframes_t buffer, period, boundary;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_sw_params_alloca(&sw);

#define SETUP(call) do {                                      \
    int rc = (call);                                           \
    if (rc < 0) {                                              \
        fprintf(stderr, "%s: %d\n", #call, rc);               \
        return rc;                                            \
    }                                                        \
} while (0)
    SETUP(snd_pcm_hw_params_any(pcm, hw));
    SETUP(snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED));
    SETUP(snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE));
    SETUP(snd_pcm_hw_params_set_channels(pcm, hw, 1));
    SETUP(snd_pcm_hw_params_set_rate(pcm, hw, RATE, 0));
    SETUP(snd_pcm_hw_params_set_period_size(pcm, hw, PERIOD, 0));
    SETUP(snd_pcm_hw_params_set_buffer_size(pcm, hw, BUFFER));
    SETUP(snd_pcm_hw_params(pcm, hw));
    SETUP(snd_pcm_get_params(pcm, &buffer, &period));
    SETUP(snd_pcm_sw_params_current(pcm, sw));
    SETUP(snd_pcm_sw_params_get_boundary(sw, &boundary));
    SETUP(snd_pcm_sw_params_set_start_threshold(pcm, sw, boundary));
    SETUP(snd_pcm_sw_params_set_stop_threshold(pcm, sw, BUFFER));
    SETUP(snd_pcm_sw_params(pcm, sw));
#undef SETUP

    printf("rate=%u period_frames=%lu buffer_frames=%lu\n",
           RATE, (unsigned long)period, (unsigned long)buffer);
    return period == PERIOD && buffer == BUFFER ? 0 : -EINVAL;
}

static void make_clip(int16_t *samples, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i)
        samples[i] = (int16_t)((int)(i % 49) - 24) * 320;
}

static int play_clip(snd_pcm_t *pcm)
{
    int16_t samples[3 * PERIOD];
    make_clip(samples, 3 * PERIOD);
    snd_pcm_sframes_t written = snd_pcm_writei(pcm, samples, 3 * PERIOD);
    if (written != 3 * PERIOD)
        return written < 0 ? (int)written : -EIO;
    int rc = snd_pcm_start(pcm);
    return rc < 0 ? rc : snd_pcm_drain(pcm);
}

static int now_ns(uint64_t *ns)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return -errno;
    *ns = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
    return 0;
}

static int play_and_drop(snd_pcm_t *pcm, unsigned delay_ms)
{
    int16_t samples[BUFFER];
    make_clip(samples, BUFFER);
    snd_pcm_sframes_t written = snd_pcm_writei(pcm, samples, BUFFER);
    if (written != BUFFER)
        return written < 0 ? (int)written : -EIO;
    int rc = snd_pcm_start(pcm);
    if (rc < 0)
        return rc;
    if ((rc = snd_pcm_nonblock(pcm, 1)) < 0)
        return rc;

    uint64_t start, now;
    rc = now_ns(&start);
    while (rc == 0) {
        rc = now_ns(&now);
        if (rc || now - start >= delay_ms * UINT64_C(1000000))
            break;
        written = snd_pcm_writei(pcm, samples, PERIOD);
        if (written == -EAGAIN || written == 0) {
            const struct timespec pause = { .tv_nsec = 500000 };
            nanosleep(&pause, NULL);
        } else if (written < 0) {
            rc = (int)written;
        }
    }
    const int dropped = snd_pcm_drop(pcm);
    const int blocking = snd_pcm_nonblock(pcm, 0);
    return rc < 0 ? rc : dropped < 0 ? dropped : blocking;
}

static int prepare(snd_pcm_t *pcm, unsigned round, const char *after, unsigned *errors)
{
    const int rc = snd_pcm_prepare(pcm);
    printf("round=%u after=%s prepare=%d\n", round, after, rc);
    if (rc < 0)
        ++*errors;
    return rc;
}

int main(int argc, char **argv)
{
    char *end;
    if (argc != 2)
        return 2;
    errno = 0;
    const unsigned long rounds = strtoul(argv[1], &end, 10);
    if (errno || *end || !rounds || rounds > 100000)
        return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);

    snd_pcm_t *pcm;
    int rc = snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_PLAYBACK, 0);
    if (rc < 0) {
        fprintf(stderr, "open: %d\n", rc);
        return 1;
    }
    uint32_t random = 0x3125762b;
    unsigned drains = 0, drops = 0, prepare_errors = 0, cut_retries = 0;
    const char *step = "configure";
    rc = configure(pcm);
    if (rc == 0) {
        step = "initial prepare";
        rc = prepare(pcm, 0, "open", &prepare_errors);
    }
    for (unsigned round = 1; rc == 0 && round <= rounds; ++round) {
        step = "drain clip";
        rc = play_clip(pcm);
        if (rc < 0)
            break;
        ++drains;
        step = "prepare after drain";
        rc = prepare(pcm, round, "drain", &prepare_errors);
        if (rc < 0)
            break;
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        for (unsigned attempt = 0; attempt < 20; ++attempt) {
            step = "cut clip";
            rc = play_and_drop(pcm, random % 61);
            if (rc != -EPIPE || attempt == 19)
                break;
            /* Retry a clip that ran out of samples before the planned cut. */
            ++cut_retries;
            step = "prepare after underrun";
            rc = prepare(pcm, round, "underrun", &prepare_errors);
            if (rc < 0)
                break;
        }
        if (rc < 0)
            break;
        ++drops;
        step = "prepare after drop";
        rc = prepare(pcm, round, "drop", &prepare_errors);
    }
    if (rc == 0) {
        step = "last replacement clip";
        rc = play_clip(pcm);
    }
    const int closed = snd_pcm_close(pcm);
    printf("cut_retries=%u\n", cut_retries);
    printf("drain_prepares=%u drop_prepares=%u prepare_errors=%u replacement=%s\n",
           drains, drops, prepare_errors, rc == 0 ? "played" : "incomplete");
    if (rc < 0)
        fprintf(stderr, "%s: %d\n", step, rc);
    if (closed < 0)
        fprintf(stderr, "close: %d\n", closed);
    return rc < 0 || closed < 0;
}

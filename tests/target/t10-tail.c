#include <alsa/asoundlib.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum {
    RATE = 22050, PERIOD = 126, RING = 504, BURSTS = 100, BLOCKS = 3,
    GUARD = 310, NS_PER_SEC = 1000000000
};

static int configure(snd_pcm_t *pcm)
{
    snd_pcm_hw_params_t *hw;
    snd_pcm_sw_params_t *sw;
    snd_pcm_uframes_t boundary, ring, period;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_sw_params_alloca(&sw);

    #define SETUP(call) do {                                      \
        int rc = (call);                                          \
        if (rc < 0) {                                             \
            fprintf(stderr, "%s: %d\n", #call, rc);                \
            return rc;                                            \
        }                                                         \
    } while (0)
    SETUP(snd_pcm_hw_params_any(pcm, hw));
    SETUP(snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED));
    SETUP(snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE));
    SETUP(snd_pcm_hw_params_set_channels(pcm, hw, 1));
    SETUP(snd_pcm_hw_params_set_rate(pcm, hw, RATE, 0));
    SETUP(snd_pcm_hw_params_set_period_size(pcm, hw, PERIOD, 0));
    SETUP(snd_pcm_hw_params_set_buffer_size(pcm, hw, RING));
    SETUP(snd_pcm_hw_params(pcm, hw));
    SETUP(snd_pcm_get_params(pcm, &ring, &period));
    if (ring != RING || period != PERIOD) {
        fprintf(stderr, "tail probe geometry: period=%lu ring=%lu\n",
                (unsigned long)period, (unsigned long)ring);
        return -EINVAL;
    }

    SETUP(snd_pcm_sw_params_current(pcm, sw));
    SETUP(snd_pcm_sw_params_get_boundary(sw, &boundary));
    SETUP(snd_pcm_sw_params_set_start_threshold(pcm, sw, boundary));
    SETUP(snd_pcm_sw_params_set_stop_threshold(pcm, sw, RING));
    SETUP(snd_pcm_sw_params(pcm, sw));
    #undef SETUP
    return 0;
}

static int write_block(snd_pcm_t *pcm, unsigned block, unsigned *sent)
{
    int16_t samples[PERIOD];
    const int16_t marker = block ? 2048 + 96 * block : 0;
    for (unsigned i = 0; i < PERIOD; ++i)
        samples[i] = marker;

    for (unsigned offset = 0; offset < PERIOD;) {
        snd_pcm_sframes_t written = snd_pcm_writei(pcm, samples + offset, PERIOD - offset);
        if (written < 0)
            return written;
        if (!written)
            return -EIO;
        offset += written;
        if (sent)
            *sent = offset;
    }
    return 0;
}

static int wait_for_xrun(snd_pcm_t *pcm, unsigned *empty)
{
    snd_pcm_status_t *status;
    snd_pcm_status_alloca(&status);
    const struct timespec pause = { .tv_nsec = 1000000 };
    for (unsigned i = 0; i < 2000; ++i) {
        int rc = snd_pcm_status(pcm, status);
        if (rc < 0)
            return rc;
        if (snd_pcm_status_get_state(status) == SND_PCM_STATE_XRUN) {
            if (snd_pcm_status_get_avail(status) == RING && !snd_pcm_status_get_delay(status))
                ++*empty;
            return 0;
        }
        nanosleep(&pause, NULL);
    }
    return -ETIMEDOUT;
}

static int write_recording_guard(snd_pcm_t *pcm)
{
    unsigned empty = 0;
    for (unsigned burst = 0; burst < 8; ++burst) {
        int rc = snd_pcm_prepare(pcm);
        for (unsigned i = 0; rc == 0 && i < BLOCKS; ++i)
            rc = write_block(pcm, GUARD, NULL);
        if (rc == 0)
            rc = snd_pcm_start(pcm);
        if (rc == 0)
            rc = wait_for_xrun(pcm, &empty);
        if (rc < 0)
            return rc;
    }
    return 0;
}

static int pace_run(snd_pcm_t *pcm, unsigned *written, bool *restart)
{
    const uint64_t period_ns = (uint64_t)PERIOD * NS_PER_SEC / RATE;
    const unsigned queued = RING / PERIOD;
    const unsigned total = BURSTS * BLOCKS;
    const unsigned first = *written;
    *restart = false;
    int rc = snd_pcm_prepare(pcm);
    while (rc == 0 && *written < total && *written - first < queued) {
        rc = write_block(pcm, *written + 1, NULL);
        if (rc == 0)
            ++*written;
    }
    if (rc == 0)
        rc = snd_pcm_start(pcm);
    struct timespec start;
    if (rc == 0 && clock_gettime(CLOCK_MONOTONIC, &start) != 0)
        rc = -errno;
    while (rc == 0 && *written < total) {
        const unsigned next = *written + 1;
        uint64_t elapsed = (*written - first - queued) * period_ns;
        if (next % 47 == 0) {
            const unsigned late = 1 + (next / 47 - 1) % 3;
            elapsed += late * period_ns;
            /* Keep the longest planned gap below the four period ring. */
            if (late == 3)
                elapsed -= period_ns / 4;
        }
        elapsed += start.tv_nsec;
        const struct timespec deadline = {
            .tv_sec = start.tv_sec + elapsed / NS_PER_SEC, .tv_nsec = elapsed % NS_PER_SEC
        };
        int status;
        do {
            status = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
        } while (status == EINTR);
        unsigned sent = 0;
        rc = status ? -status : write_block(pcm, next, &sent);
        /* A new prepare can discard queued data. Count it and keep the block IDs. */
        if (rc == -EPIPE && !sent) {
            *restart = true;
            return 0;
        }
        if (rc == 0)
            ++*written;
    }
    return rc == 0 ? snd_pcm_drain(pcm) : rc;
}

static int write_paced(snd_pcm_t *pcm, unsigned *written, unsigned *restarts)
{
    bool restart;
    int rc;
    do {
        rc = pace_run(pcm, written, &restart);
        if (restart)
            ++*restarts;
    } while (restart);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const int drain = strcmp(argv[1], "drain") == 0;
    const int pad = strcmp(argv[1], "pad") == 0;
    const int resume = strcmp(argv[1], "resume") == 0;
    const int paced = strcmp(argv[1], "paced") == 0;
    const int guard = strcmp(argv[1], "guard") == 0;
    if (!drain && !pad && !resume && !paced && !guard && strcmp(argv[1], "plain"))
        return 2;
    const struct timespec gap = { .tv_nsec = 20000000 };
    const struct timespec late = { .tv_nsec = 40000000 };
    snd_pcm_t *pcm;
    int rc = snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_PLAYBACK, 0);
    if (rc < 0) {
        fprintf(stderr, "tail probe open: %d\n", rc);
        return 1;
    }

    const unsigned runs = BURSTS + resume;
    unsigned burst = 0, written = 0, empty = 0, xruns = 0, drains = 0, padding = 0;
    const char *step = "configure";
    rc = configure(pcm);
    if (rc == 0 && (paced || guard)) {
        rc = guard ? write_recording_guard(pcm) : write_paced(pcm, &written, &xruns);
        snd_pcm_close(pcm);
        if (paced)
            printf("blocks=%u drains=%u silent_periods=0 paced_restarts=%u\n",
                   written, rc == 0, xruns);
        if (rc < 0)
            fprintf(stderr, "tail probe %s: %d\n", argv[1], rc);
        return rc < 0;
    }
    for (; rc == 0 && burst < runs; ++burst) {
        step = "prepare";
        rc = snd_pcm_prepare(pcm);
        if (rc < 0)
            break;
        step = "write";
        for (unsigned block = 1; rc == 0 && block <= BLOCKS; ++block) {
            rc = write_block(pcm, burst * BLOCKS + block, NULL);
            if (rc == 0)
                ++written;
        }
        if (rc == 0 && pad) {
            rc = write_block(pcm, 0, NULL);
            if (rc == 0)
                ++padding;
        }
        if (rc == 0) {
            step = "start";
            rc = snd_pcm_start(pcm);
        }
        if (rc < 0)
            break;
        if (drain || (resume && burst == BURSTS)) {
            step = "drain";
            rc = snd_pcm_drain(pcm);
            if (rc == 0)
                ++drains;
        } else {
            if (resume)
                nanosleep(&late, NULL);
            step = "observe XRUN";
            rc = wait_for_xrun(pcm, &empty);
            if (rc == 0)
                ++xruns;
        }
        if (rc < 0)
            break;
        if (!resume)
            nanosleep(&gap, NULL);
    }
    snd_pcm_close(pcm);
    printf("bursts=%u blocks=%u xrun=%u xrun_empty=%u drains=%u silent_periods=%u\n",
           burst, written, xruns, empty, drains, padding);
    if (rc < 0) {
        fprintf(stderr, "tail probe %s, burst %u: %d\n", step, burst + 1, rc);
        return 1;
    }
    return 0;
}
